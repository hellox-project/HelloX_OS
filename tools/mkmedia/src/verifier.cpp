#include "mkmedia/verifier.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <vector>

#include "mkmedia/block_device.h"
#include "mkmedia/config.h"
#include "mkmedia/log.h"

namespace fs = std::filesystem;

namespace mkmedia {

namespace {

struct FNode {
  std::string name;         // long name (UTF-8) if available, else 8.3
  std::string shortName;    // 11 raw bytes (as std::string)
  bool isDir = false;
  uint32_t cluster = 0;
  uint32_t size = 0;
  std::vector<FNode> children;
};

static std::string utf16_to_utf8(const std::u16string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); i++) {
    uint32_t cp = s[i];
    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size()) {
      uint32_t lo = s[i + 1];
      if (lo >= 0xDC00 && lo <= 0xDFFF) {
        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
        i++;
      }
    }
    if (cp < 0x80) {
      out.push_back((char)cp);
    } else if (cp < 0x800) {
      out.push_back((char)(0xC0 | (cp >> 6)));
      out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back((char)(0xE0 | (cp >> 12)));
      out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
      out.push_back((char)(0xF0 | (cp >> 18)));
      out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back((char)(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

struct FatReader {
  explicit FatReader(IBlockDevice& d) : dev(d) {}
  IBlockDevice& dev;
  uint64_t baseLba = 0;      // partition start
  uint32_t bytesPerSec = 512;
  uint32_t secPerClus = 0;
  uint32_t reserved = 0;
  uint32_t numFats = 0;
  uint32_t fatSz = 0;
  uint32_t totalSectors = 0;
  uint32_t rootCluster = 2;
  uint32_t fsinfoSector = 1;
  uint32_t clusterCount = 0;
  uint64_t dataLba = 0;
  std::vector<uint32_t> fat;

  uint64_t clusterBytes() const { return (uint64_t)secPerClus * bytesPerSec; }
  uint64_t clusterOffset(uint32_t clus) const {
    return (dataLba + (uint64_t)(clus - 2) * secPerClus) * bytesPerSec;
  }
  uint32_t nextCluster(uint32_t c) const {
    if (c >= fat.size()) return 0x0FFFFFFF;
    return fat[c] & 0x0FFFFFFF;
  }
  bool readCluster(uint32_t c, std::vector<uint8_t>& buf) {
    buf.resize((size_t)clusterBytes());
    return dev.read(clusterOffset(c), buf.data(), buf.size());
  }
  bool readDir(uint32_t startCluster, std::vector<FNode>& out, int depth,
               std::set<std::string>* rootShortNames) {
    if (depth > 64) return true;
    uint32_t c = startCluster;
    std::vector<uint8_t> buf;
    std::vector<std::u16string> lfnChunks;
    std::set<uint32_t> visited;
    while (c >= 2 && c <= clusterCount + 1) {
      if (!visited.insert(c).second) break;
      if (!readCluster(c, buf)) return false;
      size_t entries = buf.size() / 32;
      bool endOfDir = false;
      for (size_t i = 0; i < entries; i++) {
        const uint8_t* e = buf.data() + i * 32;
        if (e[0] == 0x00) { endOfDir = true; break; }
        if (e[0] == 0xE5) { lfnChunks.clear(); continue; }
        uint8_t attr = e[11];
        if ((attr & 0x3F) == 0x0F) {
          // LFN entry: collect chunk by sequence.
          uint8_t seq = e[0] & 0x3F;
          std::u16string chunk;
          auto add = [&](int off, int cnt) {
            for (int k = 0; k < cnt; k++) {
              uint16_t u = rd16(e + off + k * 2);
              if (u == 0 || u == 0xFFFF) continue;
              chunk.push_back((char16_t)u);
            }
          };
          add(1, 5); add(14, 6); add(28, 2);
          if (lfnChunks.size() < seq) lfnChunks.resize(seq);
          if (seq >= 1) lfnChunks[seq - 1] = chunk;
          continue;
        }
        // Short entry.
        if (attr & 0x08) { lfnChunks.clear(); continue; }  // volume label
        std::string shortName((const char*)e, 11);
        if (rootShortNames) rootShortNames->insert(shortName);

        std::u16string lfn;
        for (auto& ch : lfnChunks) lfn += ch;
        lfnChunks.clear();

        std::string name;
        if (!lfn.empty()) {
          name = utf16_to_utf8(lfn);
        } else {
          std::string base((const char*)e, 8);
          std::string ext((const char*)e + 8, 3);
          while (!base.empty() && base.back() == ' ') base.pop_back();
          while (!ext.empty() && ext.back() == ' ') ext.pop_back();
          if (base.empty()) base.assign((const char*)e, 11);
          name = base;
          if (!ext.empty()) name += "." + ext;
        }
        if (name == "." || name == "..") continue;

        FNode node;
        node.name = name;
        node.shortName = shortName;
        node.isDir = (attr & 0x10) != 0;
        node.cluster = ((uint32_t)rd16(e + 20) << 16) | rd16(e + 26);
        node.size = rd32(e + 28);
        if (node.isDir && node.cluster >= 2) {
          if (!readDir(node.cluster, node.children, depth + 1, nullptr)) return false;
        }
        out.push_back(std::move(node));
      }
      if (endOfDir) break;
      c = nextCluster(c);
    }
    return true;
  }
};

static uint32_t crcFileInFat(FatReader& r, const FNode& node) {
  uint32_t crc = 0;
  uint64_t remain = node.size;
  uint32_t c = node.cluster;
  std::vector<uint8_t> buf;
  std::set<uint32_t> visited;
  while (remain && c >= 2 && c <= r.clusterCount + 1) {
    if (!visited.insert(c).second) break;
    if (!r.readCluster(c, buf)) break;
    uint64_t take = std::min<uint64_t>(remain, buf.size());
    crc = crc32(buf.data(), (size_t)take, crc);
    remain -= take;
    c = r.nextCluster(c);
  }
  return crc;
}

static bool crcFileOnDisk(const std::string& path, uint32_t& crc, uint32_t& size) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  f.seekg(0, std::ios::end);
  std::streamoff sz = f.tellg();
  f.seekg(0, std::ios::beg);
  size = (uint32_t)sz;
  crc = 0;
  std::vector<uint8_t> buf(64 * 1024);
  while (f) {
    f.read((char*)buf.data(), buf.size());
    std::streamsize got = f.gcount();
    if (got <= 0) break;
    crc = crc32(buf.data(), (size_t)got, crc);
  }
  return true;
}

static std::string lowerPath(std::string p) {
  for (auto& c : p) {
    if (c == '\\') c = '/';
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
  }
  return p;
}

static void flatten(const std::vector<FNode>& nodes, const std::string& prefix,
                    std::map<std::string, const FNode*>& files) {
  for (auto& n : nodes) {
    std::string p = prefix.empty() ? n.name : prefix + "/" + n.name;
    if (n.isDir) flatten(n.children, p, files);
    else files[lowerPath(p)] = &n;
  }
}

static void printTree(const std::vector<FNode>& nodes, int depth) {
  for (auto& n : nodes) {
    for (int i = 0; i < depth; i++) fputs("  ", stdout);
    printf("%s%s  (%u bytes)%s\n", n.name.c_str(), n.isDir ? "/" : "", n.size,
           n.isDir ? "" : "");
    if (n.isDir) printTree(n.children, depth + 1);
  }
}

}  // namespace

bool verifyImage(IBlockDevice& dev, const Config& cfg, std::string& err) {
  FatReader r(dev);
  uint8_t sec[kSectorSize];

  if (!dev.read(0, sec, kSectorSize)) { err = "read LBA0 failed"; return false; }
  if (sec[510] != 0x55 || sec[511] != 0xAA) { err = "MBR signature missing"; return false; }
  const uint8_t* pe = sec + 0x1BE;
  uint8_t type = pe[4];
  if (type != 0x0C && type != 0x0B) { err = "partition is not FAT32"; return false; }
  r.baseLba = rd32(pe + 8);
  uint32_t partSectors = rd32(pe + 12);
  if (r.baseLba == 0 || partSectors == 0) { err = "invalid partition entry"; return false; }

  if (!dev.read(r.baseLba * kSectorSize, sec, kSectorSize)) { err = "read BPB failed"; return false; }
  r.bytesPerSec = rd16(sec + 11);
  r.secPerClus = sec[13];
  r.reserved = rd16(sec + 14);
  r.numFats = sec[16];
  r.fatSz = rd32(sec + 36);
  r.totalSectors = rd32(sec + 32);
  r.rootCluster = rd32(sec + 44);
  r.fsinfoSector = rd16(sec + 48);
  if (r.bytesPerSec != kSectorSize || r.secPerClus == 0 || r.numFats == 0 || r.fatSz == 0 ||
      r.totalSectors == 0 || r.rootCluster < 2) {
    err = "invalid FAT32 BPB";
    return false;
  }
  uint64_t dataSectors = (uint64_t)r.totalSectors - r.reserved - (uint64_t)r.numFats * r.fatSz;
  r.clusterCount = (uint32_t)(dataSectors / r.secPerClus);
  r.dataLba = r.baseLba + r.reserved + (uint64_t)r.numFats * r.fatSz;
  log_info("verify: partLba=%llu totalSec=%u spc=%u fatSz=%u clusters=%u",
           (unsigned long long)r.baseLba, r.totalSectors, r.secPerClus, r.fatSz,
           r.clusterCount);

  // FSInfo.
  if (!dev.read((r.baseLba + r.fsinfoSector) * kSectorSize, sec, kSectorSize)) {
    err = "read FSInfo failed"; return false;
  }
  if (rd32(sec) != 0x41615252 || rd32(sec + 484) != 0x61417272) {
    err = "FSInfo signatures invalid"; return false;
  }
  uint32_t fsFree = rd32(sec + 488);

  // FAT mirror check.
  uint64_t fatBytes = (uint64_t)r.fatSz * kSectorSize;
  std::vector<uint8_t> fat1((size_t)fatBytes), fat2((size_t)fatBytes);
  uint64_t fat1Lba = r.baseLba + r.reserved;
  if (!dev.read(fat1Lba * kSectorSize, fat1.data(), fat1.size())) { err = "read FAT1 failed"; return false; }
  if (!dev.read((fat1Lba + r.fatSz) * kSectorSize, fat2.data(), fat2.size())) {
    err = "read FAT2 failed"; return false;
  }
  if (memcmp(fat1.data(), fat2.data(), fat1.size()) != 0) { err = "FAT mirror mismatch"; return false; }

  r.fat.resize((size_t)r.clusterCount + 2);
  for (size_t i = 0; i < r.fat.size(); i++) r.fat[i] = rd32(fat1.data() + i * 4);

  // Free count.
  uint32_t actualFree = 0;
  for (uint32_t c = 2; c <= r.clusterCount + 1; c++)
    if ((r.fat[c] & 0x0FFFFFFF) == 0) actualFree++;
  if (actualFree != fsFree) {
    log_warn("FSInfo free_count=%u but actual free=%u", fsFree, actualFree);
    err = "FSInfo free count mismatch";
    return false;
  }

  std::vector<FNode> root;
  std::set<std::string> rootShorts;
  if (!r.readDir(r.rootCluster, root, 0, &rootShorts)) { err = "read root directory failed"; return false; }

  auto has = [&](const char* n) { return rootShorts.count(std::string(n, 11)) != 0; };
  if (!has("OSLOADR BIN")) { err = "OSLOADR BIN not found in root"; return false; }
  if (!has("OSKERNL BIN")) { err = "OSKERNL BIN not found in root"; return false; }

  // Compare with source tree, if available.
  if (!cfg.srcDir.empty() && fs::is_directory(cfg.srcDir)) {
    std::map<std::string, const FNode*> files;
    flatten(root, "", files);
    std::error_code ec;
    size_t checked = 0;
    for (auto it = fs::recursive_directory_iterator(cfg.srcDir, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
      if (ec) break;
      if (!it->is_regular_file()) continue;
      fs::path rel = fs::relative(it->path(), cfg.srcDir, ec);
      if (ec) break;
      std::string key = lowerPath(rel.generic_string());
      auto fit = files.find(key);
      if (fit == files.end()) { err = "missing in image: " + rel.generic_string(); return false; }
      uint32_t srcCrc = 0, srcSize = 0;
      if (!crcFileOnDisk(it->path().string(), srcCrc, srcSize)) {
        err = "cannot read source file: " + it->path().string();
        return false;
      }
      if (srcSize != fit->second->size) {
        err = "size mismatch: " + rel.generic_string();
        return false;
      }
      uint32_t imgCrc = crcFileInFat(r, *fit->second);
      if (imgCrc != srcCrc) {
        err = "content mismatch: " + rel.generic_string();
        return false;
      }
      checked++;
    }
    log_info("verify: compared %zu source files OK", checked);
  }

  log_info("verify: OK (%zu root entries)", root.size());
  return true;
}

bool listImage(IBlockDevice& dev, std::string& err) {
  FatReader r(dev);
  uint8_t sec[kSectorSize];
  if (!dev.read(0, sec, kSectorSize)) { err = "read LBA0 failed"; return false; }
  if (sec[510] != 0x55 || sec[511] != 0xAA) { err = "MBR signature missing"; return false; }
  r.baseLba = rd32(sec + 0x1BE + 8);
  if (!dev.read(r.baseLba * kSectorSize, sec, kSectorSize)) { err = "read BPB failed"; return false; }
  r.bytesPerSec = rd16(sec + 11);
  r.secPerClus = sec[13];
  r.reserved = rd16(sec + 14);
  r.numFats = sec[16];
  r.fatSz = rd32(sec + 36);
  r.totalSectors = rd32(sec + 32);
  r.rootCluster = rd32(sec + 44);
  uint64_t dataSectors = (uint64_t)r.totalSectors - r.reserved - (uint64_t)r.numFats * r.fatSz;
  r.clusterCount = (uint32_t)(dataSectors / r.secPerClus);
  r.dataLba = r.baseLba + r.reserved + (uint64_t)r.numFats * r.fatSz;
  uint64_t fatBytes = (uint64_t)r.fatSz * kSectorSize;
  std::vector<uint8_t> fat1((size_t)fatBytes);
  if (!dev.read((r.baseLba + r.reserved) * kSectorSize, fat1.data(), fat1.size())) {
    err = "read FAT failed"; return false;
  }
  r.fat.resize((size_t)r.clusterCount + 2);
  for (size_t i = 0; i < r.fat.size(); i++) r.fat[i] = rd32(fat1.data() + i * 4);
  std::vector<FNode> root;
  if (!r.readDir(r.rootCluster, root, 0, nullptr)) { err = "read root failed"; return false; }
  printTree(root, 0);
  return true;
}

}  // namespace mkmedia
