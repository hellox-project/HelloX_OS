#include "mkmedia/fat32.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>

#include "mkmedia/block_device.h"
#include "mkmedia/config.h"
#include "mkmedia/log.h"

namespace fs = std::filesystem;

namespace mkmedia {

static const uint32_t kEoc = 0x0FFFFFFF;
static const uint32_t kFatMask = 0x0FFFFFFF;

// ---------------------------------------------------------------- geometry
static int preferredSpc(uint64_t volumeSectors, uint32_t ss) {
  uint64_t bytes = volumeSectors * ss;
  const uint64_t MB = 1024ull * 1024;
  if (bytes < 64 * MB) return 1;
  if (bytes < 512 * MB) return 4;
  if (bytes < 2ull * 1024 * MB) return 8;
  if (bytes < 8ull * 1024 * MB) return 16;
  if (bytes < 32ull * 1024 * MB) return 64;
  return 128;
}

static bool tryGeometry(uint32_t ss, uint64_t vol, int spc, Fat32Geometry& g) {
  const uint32_t reserved = 32, numFats = 2;
  if (vol < (uint64_t)reserved + numFats + 1) return false;
  uint64_t fatSz = ((vol / (uint64_t)spc) + 2) * 4 / ss + 1;
  for (int it = 0; it < 32; ++it) {
    if (vol <= reserved + (uint64_t)numFats * fatSz) return false;
    uint64_t dataSec = vol - reserved - (uint64_t)numFats * fatSz;
    uint64_t clusters = dataSec / (uint64_t)spc;
    uint64_t need = (((clusters + 2) * 4) + ss - 1) / ss;
    if (need == fatSz) break;
    fatSz = need;
  }
  if (vol <= reserved + (uint64_t)numFats * fatSz) return false;
  uint64_t dataSec = vol - reserved - (uint64_t)numFats * fatSz;
  uint64_t clusters = dataSec / (uint64_t)spc;
  if (clusters < 65525) return false;                 // FAT32 lower bound
  if (clusters > 0x0FFFFFF4ull) return false;         // 28-bit FAT
  if (fatSz == 0 || fatSz > 0xFFFFFFFFull) return false;
  uint64_t total = reserved + (uint64_t)numFats * fatSz + clusters * (uint64_t)spc;
  if (total > 0xFFFFFFF0ull) return false;

  g = Fat32Geometry{};
  g.sectorSize = ss;
  g.secPerClus = (uint8_t)spc;
  g.reserved = (uint16_t)reserved;
  g.numFats = (uint8_t)numFats;
  g.fatSz = (uint32_t)fatSz;
  g.totalSectors = (uint32_t)total;
  g.clusterCount = (uint32_t)clusters;
  g.rootCluster = 2;
  g.fsinfoSector = 1;
  g.backupBootSector = 6;
  g.backupFsinfoSector = 7;
  return true;
}

bool computeGeometry(uint32_t ss, uint64_t volumeSectors, Fat32Geometry& g,
                     std::string& err) {
  if (ss != kSectorSize) { err = "unsupported sector size"; return false; }
  if (volumeSectors < 1024) { err = "volume too small"; return false; }
  if (volumeSectors > 0xFFFFFFF0ull) { err = "volume too large (FAT32 max ~2TB)"; return false; }

  int pref = preferredSpc(volumeSectors, ss);
  int all[8] = {1, 2, 4, 8, 16, 32, 64, 128};
  std::sort(all, all + 8, [pref](int a, int b) {
    int da = std::abs((int)std::log2((double)a) - (int)std::log2((double)pref));
    int db = std::abs((int)std::log2((double)b) - (int)std::log2((double)pref));
    if (da != db) return da < db;
    return a < b;
  });
  for (int i = 0; i < 8; ++i) {
    if (tryGeometry(ss, volumeSectors, all[i], g)) {
      return true;
    }
  }
  err = "cannot find a valid FAT32 geometry for this volume size";
  return false;
}

// ---------------------------------------------------------------- helpers
static std::u16string utf8_to_utf16(const std::string& s) {
  std::u16string out;
  size_t i = 0;
  while (i < s.size()) {
    unsigned char c = (unsigned char)s[i];
    uint32_t cp = 0;
    int extra = 0;
    if (c < 0x80) { cp = c; extra = 0; }
    else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
    else { cp = '?'; extra = 0; }
    i++;
    for (int k = 0; k < extra && i < s.size(); k++, i++)
      cp = (cp << 6) | ((unsigned char)s[i] & 0x3F);
    if (cp <= 0xFFFF) {
      out.push_back((char16_t)cp);
    } else {
      cp -= 0x10000;
      out.push_back((char16_t)(0xD800 + (cp >> 10)));
      out.push_back((char16_t)(0xDC00 + (cp & 0x3FF)));
    }
  }
  return out;
}

static uint8_t lfnChecksum(const uint8_t sn[11]) {
  uint8_t s = 0;
  for (int i = 0; i < 11; i++) s = (uint8_t)(((s & 1) ? 0x80 : 0) + (s >> 1) + sn[i]);
  return s;
}

static bool isClean83(const std::string& name, bool isDir) {
  if (name.empty()) return false;
  for (unsigned char c : name) {
    if (c < 0x20 || c >= 0x80) return false;
    if (c >= 'a' && c <= 'z') return false;
    if (c == ' ') return false;
    static const char* bad = "\"*+,/:;<=>?[\\]|";
    if (strchr(bad, c)) return false;
  }
  size_t dot = name.rfind('.');
  std::string base = name, ext;
  if (!isDir && dot != std::string::npos && dot != 0 && dot + 1 < name.size()) {
    base = name.substr(0, dot);
    ext = name.substr(dot + 1);
  } else if (dot != std::string::npos) {
    return false;
  }
  if (base.empty() || base.size() > 8) return false;
  if (!isDir && ext.size() > 3) return false;
  return true;
}

static void splitBaseExt(const std::string& name, bool isDir, std::string& base,
                         std::string& ext) {
  std::string n = name;
  // strip trailing dots/spaces
  while (!n.empty() && (n.back() == '.' || n.back() == ' ')) n.pop_back();
  size_t dot = n.rfind('.');
  if (!isDir && dot != std::string::npos && dot != 0) {
    base = n.substr(0, dot);
    ext = n.substr(dot + 1);
  } else {
    base = n;
    ext.clear();
  }
}

static void sanitize83(std::string& s, size_t maxlen) {
  static const char* bad = "\"*+,/:;<=>?[\\]|";
  for (auto& ch : s) {
    unsigned char c = (unsigned char)ch;
    if (c < 0x20 || c >= 0x80 || c == ' ' || strchr(bad, c)) {
      ch = '_';
    } else if (c >= 'a' && c <= 'z') {
      ch = (char)(c - 32);
    }
  }
  if (s.size() > maxlen) s = s.substr(0, maxlen);
}

static void fatDateTime(bool reproducible, uint16_t& date, uint16_t& time) {
  int Y = 2020, M = 1, D = 1, h = 0, mi = 0, s = 0;
  if (!reproducible) {
    std::time_t t = std::time(nullptr);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    Y = tmv.tm_year + 1900; M = tmv.tm_mon + 1; D = tmv.tm_mday;
    h = tmv.tm_hour; mi = tmv.tm_min; s = tmv.tm_sec;
  }
  date = (uint16_t)(((Y - 1980) << 9) | (M << 5) | D);
  time = (uint16_t)((h << 11) | (mi << 5) | (s / 2));
}

// ---------------------------------------------------------------- volume
Fat32Volume::Fat32Volume(IBlockDevice& dev, uint64_t partLba,
                         const Fat32Geometry& g, const Config& cfg)
    : dev_(dev), partLba_(partLba), geo_(g), cfg_(const_cast<Config&>(cfg)) {}

Fat32Volume::~Fat32Volume() = default;

uint64_t Fat32Volume::clusterByteOffset(uint32_t clus) const {
  uint64_t lba = partLba_ + geo_.dataStartSector() +
                 (uint64_t)(clus - 2) * geo_.secPerClus;
  return lba * geo_.sectorSize;
}

void Fat32Volume::setFat(uint32_t clus, uint32_t value) {
  if (clus < fat_.size()) fat_[clus] = value & kFatMask;
}

uint32_t Fat32Volume::allocCluster() {
  std::vector<uint32_t> v;
  if (!allocClusters(1, v)) return 0;
  return v[0];
}

bool Fat32Volume::allocClusters(uint32_t n, std::vector<uint32_t>& out) {
  out.clear();
  if (n == 0) return true;
  if (n > freeCount_) return false;
  const uint32_t maxc = geo_.clusterCount + 1;

  // Try a contiguous run starting from nextFree_, then wrap from 2.
  for (int pass = 0; pass < 2; ++pass) {
    uint32_t start = (pass == 0) ? nextFree_ : 2;
    uint32_t end = (pass == 0) ? maxc : nextFree_;
    if (start < 2) start = 2;
    for (uint32_t s = start; s <= end && (s + n - 1) <= maxc; ++s) {
      bool ok = true;
      for (uint32_t k = 0; k < n; ++k)
        if (fat_[s + k] != 0) { ok = false; break; }
      if (!ok) continue;
      out.resize(n);
      for (uint32_t k = 0; k < n; ++k) {
        out[k] = s + k;
        fat_[s + k] = (k + 1 < n) ? (s + k + 1) : kEoc;
      }
      freeCount_ -= n;
      nextFree_ = s + n;
      return true;
    }
  }

  // Fallback: non-contiguous.
  for (uint32_t c = 2; c <= maxc && out.size() < n; ++c)
    if (fat_[c] == 0) out.push_back(c);
  if (out.size() < n) return false;
  for (size_t k = 0; k < out.size(); ++k)
    fat_[out[k]] = (k + 1 < out.size()) ? out[k + 1] : kEoc;
  freeCount_ -= n;
  nextFree_ = out.back() + 1;
  return true;
}

bool Fat32Volume::writeCluster(uint32_t clus, const uint8_t* data, uint32_t len) {
  uint32_t cb = geo_.clusterBytes();
  std::vector<uint8_t> buf(cb, 0);
  if (len > cb) len = cb;
  if (data && len) memcpy(buf.data(), data, len);
  return dev_.write(clusterByteOffset(clus), buf.data(), cb);
}

bool Fat32Volume::readCluster(uint32_t clus, std::vector<uint8_t>& out) {
  out.resize(geo_.clusterBytes());
  return dev_.read(clusterByteOffset(clus), out.data(), out.size());
}

// ---------------------------------------------------------------- format
bool Fat32Volume::writeBpb(std::string& err) {
  uint8_t b[kSectorSize];
  memset(b, 0, sizeof(b));
  b[0] = 0xEB; b[1] = 0x58; b[2] = 0x90;
  memcpy(b + 3, "HXOS    ", 8);
  wr16(b + 11, (uint16_t)geo_.sectorSize);
  b[13] = geo_.secPerClus;
  wr16(b + 14, geo_.reserved);
  b[16] = geo_.numFats;
  wr16(b + 17, 0);
  wr16(b + 19, 0);
  b[21] = 0xF8;
  wr16(b + 22, 0);
  wr16(b + 24, 63);
  wr16(b + 26, 255);
  wr32(b + 28, (uint32_t)partLba_);
  wr32(b + 32, geo_.totalSectors);
  wr32(b + 36, geo_.fatSz);
  wr16(b + 40, 0);
  wr16(b + 42, 0);
  wr32(b + 44, geo_.rootCluster);
  wr16(b + 48, (uint16_t)geo_.fsinfoSector);
  wr16(b + 50, (uint16_t)geo_.backupBootSector);
  b[64] = 0x80;
  b[66] = 0x29;
  wr32(b + 67, volumeId_);
  char lab[11];
  memset(lab, ' ', 11);
  for (size_t i = 0; i < cfg_.label.size() && i < 11; i++) {
    char c = cfg_.label[i];
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    lab[i] = c;
  }
  memcpy(b + 71, lab, 11);
  memcpy(b + 82, "FAT32   ", 8);
  b[510] = 0x55; b[511] = 0xAA;

  uint64_t off = partLba_ * geo_.sectorSize;
  if (!dev_.write(off, b, kSectorSize)) { err = "write BPB failed"; return false; }
  uint64_t bk = (partLba_ + geo_.backupBootSector) * geo_.sectorSize;
  if (!dev_.write(bk, b, kSectorSize)) { err = "write backup BPB failed"; return false; }
  return true;
}

bool Fat32Volume::writeFsinfo(std::string& err) {
  uint8_t b[kSectorSize];
  memset(b, 0, sizeof(b));
  wr32(b + 0, 0x41615252);
  wr32(b + 484, 0x61417272);
  wr32(b + 488, freeCount_);
  wr32(b + 492, nextFree_);
  wr32(b + 508, 0xAA550000);
  uint64_t off = (partLba_ + geo_.fsinfoSector) * geo_.sectorSize;
  if (!dev_.write(off, b, kSectorSize)) { err = "write FSInfo failed"; return false; }
  uint64_t bk = (partLba_ + geo_.backupFsinfoSector) * geo_.sectorSize;
  if (!dev_.write(bk, b, kSectorSize)) { err = "write backup FSInfo failed"; return false; }
  return true;
}

bool Fat32Volume::flushFat(std::string& err) {
  uint64_t bytes = (uint64_t)geo_.fatSz * geo_.sectorSize;
  std::vector<uint8_t> buf((size_t)bytes, 0);
  size_t need = ((size_t)geo_.clusterCount + 2) * 4;
  if (need > buf.size()) { err = "FAT too small for cluster count"; return false; }
  for (size_t i = 0; i < (size_t)geo_.clusterCount + 2; i++) wr32(buf.data() + i * 4, fat_[i]);
  uint64_t fat1 = (partLba_ + geo_.reserved) * geo_.sectorSize;
  uint64_t fat2 = fat1 + bytes;
  if (!dev_.write(fat1, buf.data(), buf.size())) { err = "write FAT1 failed"; return false; }
  if (!dev_.write(fat2, buf.data(), buf.size())) { err = "write FAT2 failed"; return false; }
  return true;
}

bool Fat32Volume::format(std::string& err) {
  fat_.assign((size_t)geo_.clusterCount + 2, 0);
  fat_[0] = 0x0FFFFFF8;
  fat_[1] = 0x0FFFFFFF;
  fat_[2] = kEoc;  // root directory occupies cluster 2
  freeCount_ = geo_.clusterCount - 1;
  nextFree_ = 3;

  volumeId_ = cfg_.volumeId;
  if (volumeId_ == 0) {
    if (cfg_.reproducible) volumeId_ = 0x48454C58;  // "HELX"
    else volumeId_ = (uint32_t)std::time(nullptr) ^ 0x48454C58u;
  }

  if (!writeBpb(err)) return false;
  if (!writeFsinfo(err)) return false;
  // Write an initial zeroed FAT so the volume is structurally valid even if
  // import is interrupted; finalize() rewrites it.
  if (!flushFat(err)) return false;
  formatted_ = true;
  log_info("FAT32 geometry: spc=%u reserved=%u fatSz=%u clusters=%u clusterBytes=%u",
           geo_.secPerClus, geo_.reserved, geo_.fatSz, geo_.clusterCount, geo_.clusterBytes());
  return true;
}

// ---------------------------------------------------------------- names
bool Fat32Volume::buildShortName(const std::string& name, bool isDir,
                                 const std::string& forced, Dir& dir,
                                 uint8_t outShort[11], bool& needLfn) {
  needLfn = false;
  memset(outShort, ' ', 11);
  if (!forced.empty()) {
    std::string base, ext;
    splitBaseExt(forced, isDir, base, ext);
    sanitize83(base, 8);
    sanitize83(ext, 3);
    if (base.empty()) base = "FILE";
    memcpy(outShort, base.data(), base.size());
    if (!ext.empty()) memcpy(outShort + 8, ext.data(), ext.size());
    dir.shortNames.emplace_back((const char*)outShort, 11);
    return true;
  }

  std::string base, ext;
  splitBaseExt(name, isDir, base, ext);
  sanitize83(base, 8);
  sanitize83(ext, 3);
  if (base.empty()) base = isDir ? "DIR" : "FILE";

  auto fill = [](uint8_t* dst, const std::string& b, const std::string& e) {
    memset(dst, ' ', 11);
    size_t bl = std::min<size_t>(b.size(), 8);
    memcpy(dst, b.data(), bl);
    if (!e.empty()) {
      size_t el = std::min<size_t>(e.size(), 3);
      memcpy(dst + 8, e.data(), el);
    }
  };

  uint8_t sn[11];
  fill(sn, base, ext);
  std::string key((const char*)sn, 11);
  int n = 1;
  while (std::find(dir.shortNames.begin(), dir.shortNames.end(), key) != dir.shortNames.end()) {
    char suffix[16];
    snprintf(suffix, sizeof(suffix), "~%d", n++);
    size_t sl = strlen(suffix);
    size_t keep = (sl < 8) ? (8 - sl) : 0;
    std::string b2 = base.substr(0, keep) + suffix;
    fill(sn, b2, ext);
    key.assign((const char*)sn, 11);
    needLfn = true;
  }
  memcpy(outShort, sn, 11);
  dir.shortNames.push_back(key);
  if (!isClean83(name, isDir)) needLfn = true;
  return true;
}

void Fat32Volume::appendLfn(Dir& dir, const std::string& name,
                            const uint8_t shortName[11]) {
  std::u16string u = utf8_to_utf16(name);
  // Ensure a null terminator when length is a multiple of 13.
  if (u.size() % 13 == 0) u.push_back(0);
  size_t entries = (u.size() + 12) / 13;
  if (entries == 0) entries = 1;
  if (entries > 20) entries = 20;  // 255 UTF-16 chars max
  u.resize(entries * 13, 0xFFFF);
  uint8_t checksum = lfnChecksum(shortName);

  for (int idx = (int)entries - 1; idx >= 0; --idx) {
    uint8_t e[32];
    memset(e, 0, sizeof(e));
    e[0] = (uint8_t)(idx + 1);
    if (idx == (int)entries - 1) e[0] |= 0x40;
    e[11] = 0x0F;
    e[12] = 0;
    e[13] = checksum;
    int pos = idx * 13;
    auto put = [&](int off, int start, int count) {
      for (int k = 0; k < count; k++) wr16(e + off + k * 2, (uint16_t)u[pos + start + k]);
    };
    put(1, 0, 5);
    put(14, 5, 6);
    put(28, 11, 2);
    dir.entries.insert(dir.entries.end(), e, e + 32);
  }
}

void Fat32Volume::appendShortEntry(Dir& dir, const uint8_t shortName[11],
                                   uint8_t attr, uint32_t firstCluster,
                                   uint32_t size) {
  uint8_t e[32];
  memset(e, 0, sizeof(e));
  memcpy(e, shortName, 11);
  e[11] = attr;
  uint16_t date, time;
  fatDateTime(cfg_.reproducible, date, time);
  wr16(e + 14, time);
  wr16(e + 16, date);
  wr16(e + 18, date);
  wr16(e + 20, (uint16_t)((firstCluster >> 16) & 0xFFFF));
  wr16(e + 22, time);
  wr16(e + 24, date);
  wr16(e + 26, (uint16_t)(firstCluster & 0xFFFF));
  wr32(e + 28, size);
  dir.entries.insert(dir.entries.end(), e, e + 32);
}

bool Fat32Volume::flushDir(Dir& dir, std::string& err) {
  uint32_t cb = geo_.clusterBytes();
  uint32_t need = (uint32_t)((dir.entries.size() + cb - 1) / cb);
  if (need == 0) need = 1;

  if (dir.start == 0) {
    dir.start = allocCluster();
    if (!dir.start) { err = "out of clusters for directory"; return false; }
  }

  // Walk existing chain.
  std::vector<uint32_t> chain;
  uint32_t c = dir.start;
  const uint32_t maxc = geo_.clusterCount + 1;
  while (c >= 2 && c <= maxc) {
    chain.push_back(c);
    uint32_t nx = fat_[c];
    if (nx >= 0x0FFFFFF8 || nx < 2 || nx > maxc) break;
    c = nx;
  }
  if (chain.size() < need) {
    uint32_t more = need - (uint32_t)chain.size();
    std::vector<uint32_t> extra;
    if (!allocClusters(more, extra)) { err = "out of clusters for directory"; return false; }
    setFat(chain.back(), extra[0]);
    chain.insert(chain.end(), extra.begin(), extra.end());
  } else if (chain.size() > need) {
    setFat(chain[need - 1], kEoc);
    chain.resize(need);
  }
  // Ensure the final cluster is EOC.
  setFat(chain.back(), kEoc);

  for (uint32_t i = 0; i < chain.size(); i++) {
    size_t off = (size_t)i * cb;
    uint32_t len = 0;
    if (off < dir.entries.size())
      len = (uint32_t)std::min<size_t>(cb, dir.entries.size() - off);
    if (!writeCluster(chain[i], dir.entries.data() + off, len)) {
      err = "write directory cluster failed";
      return false;
    }
  }
  return true;
}

bool Fat32Volume::writeFileData(const std::string& path, uint32_t& firstCluster,
                                uint32_t& size, std::string& err) {
  firstCluster = 0;
  size = 0;
  std::error_code ec;
  uint64_t fsz = fs::file_size(path, ec);
  if (ec) { err = "cannot stat " + path; return false; }
  if (fsz > 0xFFFFFFFFull) { err = "file too large for FAT32 (>4GB): " + path; return false; }
  size = (uint32_t)fsz;
  if (fsz == 0) return true;

  uint32_t cb = geo_.clusterBytes();
  uint32_t nclusters = (uint32_t)((fsz + cb - 1) / cb);
  std::vector<uint32_t> chain;
  if (!allocClusters(nclusters, chain)) { err = "out of clusters"; return false; }
  firstCluster = chain[0];

  std::ifstream f(path, std::ios::binary);
  if (!f) { err = "cannot open " + path; return false; }
  std::vector<uint8_t> buf(cb);
  for (uint32_t i = 0; i < nclusters; i++) {
    uint64_t remain = fsz - (uint64_t)i * cb;
    uint32_t want = (uint32_t)std::min<uint64_t>(cb, remain);
    f.read((char*)buf.data(), want);
    if ((uint32_t)f.gcount() != want) { err = "short read: " + path; return false; }
    if (!writeCluster(chain[i], buf.data(), want)) { err = "write file data failed"; return false; }
  }
  return true;
}

bool Fat32Volume::processDir(Dir& dir, const std::string& srcDir, bool isRoot,
                             std::string& err) {
  std::error_code ec;
  std::vector<fs::directory_entry> list;
  for (auto& e : fs::directory_iterator(srcDir, ec)) list.push_back(e);
  if (ec) { err = "cannot read directory " + srcDir; return false; }
  std::sort(list.begin(), list.end(), [](const fs::directory_entry& a,
                                         const fs::directory_entry& b) {
    return to_lower(a.path().filename().string()) < to_lower(b.path().filename().string());
  });

  for (auto& e : list) {
    std::string name = e.path().filename().string();
    if (name == "." || name == "..") continue;

    if (e.is_directory(ec)) {
      // Allocate the subdirectory's first cluster, add its entry to the parent.
      uint32_t start = allocCluster();
      if (!start) { err = "out of clusters for subdirectory"; return false; }

      uint8_t sn[11];
      bool needLfn = false;
      if (!buildShortName(name, true, "", dir, sn, needLfn)) return false;
      if (needLfn) appendLfn(dir, name, sn);
      appendShortEntry(dir, sn, 0x10, start, 0);

      Dir sub;
      sub.start = start;
      sub.parent = dir.start;
      uint8_t dot[11], dotdot[11];
      memset(dot, ' ', 11); dot[0] = '.';
      memset(dotdot, ' ', 11); dotdot[0] = '.'; dotdot[1] = '.';
      appendShortEntry(sub, dot, 0x10, start, 0);
      appendShortEntry(sub, dotdot, 0x10, (dir.start == geo_.rootCluster) ? 0 : dir.start, 0);

      if (!processDir(sub, e.path().string(), false, err)) return false;
      if (!flushDir(sub, err)) return false;
    } else if (e.is_regular_file(ec)) {
      uint32_t firstClus = 0, size = 0;
      if (!writeFileData(e.path().string(), firstClus, size, err)) return false;

      std::string forced;
      if (isRoot) {
        std::string ln = to_lower(name);
        if (ln == "osloadr.bin") forced = "OSLOADR.BIN";
        else if (ln == "oskernl.bin") forced = "OSKERNL.BIN";
        else if (ln == "usragent.bin") forced = "USRAGENT.BIN";
      }
      uint8_t sn[11];
      bool needLfn = false;
      if (!buildShortName(name, false, forced, dir, sn, needLfn)) return false;
      if (needLfn) appendLfn(dir, name, sn);
      appendShortEntry(dir, sn, 0x20, firstClus, size);
    } else {
      log_warn("skipping non-regular file: %s", e.path().string().c_str());
    }
  }
  return true;
}

bool Fat32Volume::importTree(const std::string& srcDir, std::string& err) {
  std::error_code ec;
  if (!fs::is_directory(srcDir, ec)) { err = "source directory not found: " + srcDir; return false; }

  Dir root;
  root.start = geo_.rootCluster;
  root.parent = 0;
  // Volume label entry.
  uint8_t lab[11];
  memset(lab, ' ', 11);
  for (size_t i = 0; i < cfg_.label.size() && i < 11; i++) {
    char c = cfg_.label[i];
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    lab[i] = c;
  }
  appendShortEntry(root, lab, 0x08, 0, 0);

  if (!processDir(root, srcDir, true, err)) return false;
  if (!flushDir(root, err)) return false;
  log_info("imported %s into FAT32 root", srcDir.c_str());
  return true;
}

bool Fat32Volume::finalize(std::string& err) {
  if (!formatted_) { err = "volume not formatted"; return false; }
  if (!flushFat(err)) return false;
  if (!writeFsinfo(err)) return false;
  if (!dev_.flush()) { err = "flush failed"; return false; }
  return true;
}

}  // namespace mkmedia
