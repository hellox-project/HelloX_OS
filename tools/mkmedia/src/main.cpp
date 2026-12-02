#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "mkmedia/block_device.h"
#include "mkmedia/boot.h"
#include "mkmedia/config.h"
#include "mkmedia/fat32.h"
#include "mkmedia/log.h"
#include "mkmedia/verifier.h"
#include "mkmedia/vhd.h"

namespace fs = std::filesystem;
using namespace mkmedia;

static void usage() {
  printf(
      "mkmedia - HelloX boot media builder\n"
      "\n"
      "Usage:\n"
      "  mkmedia vhd  --out <file.vhd> [--size 256M] [--src bin/import] [--bootsect bin/bootsect]\n"
      "  mkmedia raw  --out <file.img> [--size 256M] [--src bin/import]\n"
      "  mkmedia usb  --disk <N|/dev/sdX> [--src bin/import] [--force]\n"
      "  mkmedia verify <file.vhd|file.img> [--src bin/import]\n"
      "  mkmedia ls     <file.vhd|file.img>\n"
      "  mkmedia list\n"
      "\n"
      "Options:\n"
      "  --part-offset <sectors>  partition start (default 2048 = 1MiB)\n"
      "  --label <name>           FAT32 volume label (default HX_SYSTEM)\n"
      "  --volume-id <hex>        volume serial (0 = derive)\n"
      "  --force                  allow non-removable / skip confirmation\n"
      "  --dry-run                parse and print plan, do not write\n"
      "  --verify                 verify after creating\n"
      "  --reproducible           fixed timestamps / ids for release images\n"
      "  --raw-loader             also write raw osloadr.bin at LBA2 (legacy)\n"
      "  --log <file>             append log to file\n");
}

static uint64_t parseSize(const std::string& s, bool& ok) {
  ok = true;
  if (s.empty()) { ok = false; return 0; }
  char* end = nullptr;
  unsigned long long v = strtoull(s.c_str(), &end, 0);
  if (!end || *end == 0) return (uint64_t)v;
  uint64_t mul = 1;
  std::string suf = end;
  for (auto& c : suf) c = (char)tolower((unsigned char)c);
  if (suf == "k" || suf == "kb") mul = 1024ull;
  else if (suf == "m" || suf == "mb") mul = 1024ull * 1024;
  else if (suf == "g" || suf == "gb") mul = 1024ull * 1024 * 1024;
  else if (suf == "t" || suf == "tb") mul = 1024ull * 1024 * 1024 * 1024;
  else { ok = false; return 0; }
  return (uint64_t)v * mul;
}

static bool confirmTarget(const Config& cfg, const std::string& what) {
  if (cfg.force) return true;
  fprintf(stderr,
          "\n*** WARNING: this will overwrite %s ***\n"
          "Type YES to continue: ",
          what.c_str());
  std::string line;
  if (!std::getline(std::cin, line)) return false;
  return line == "YES";
}

static bool buildVolume(IBlockDevice& dev, uint64_t diskBytes, const Config& cfg,
                        bool isVhd, std::string& err) {
  uint64_t totalSectors = diskBytes / kSectorSize;
  if (totalSectors <= cfg.partOffset + 64) { err = "target too small"; return false; }
  uint64_t volumeSectors = totalSectors - cfg.partOffset;

  Fat32Geometry geo;
  if (!computeGeometry(kSectorSize, volumeSectors, geo, err)) return false;

  uint8_t boot[kSectorSize];
  if (!loadBootSector(cfg.bootsectPath, boot, err)) return false;

  log_info("target: %llu bytes, partLba=%u, volume=%u sectors, spc=%u",
           (unsigned long long)diskBytes, cfg.partOffset, geo.totalSectors,
           geo.secPerClus);

  if (cfg.dryRun) {
    log_info("dry-run: no data written");
    return true;
  }

  if (!installBootSector(dev, boot, cfg.partOffset, geo.totalSectors, err)) return false;

  Fat32Volume vol(dev, cfg.partOffset, geo, cfg);
  if (!vol.format(err)) return false;
  if (!vol.importTree(cfg.srcDir, err)) return false;
  if (!vol.finalize(err)) return false;

  if (cfg.rawLoader) {
    std::string p = cfg.srcDir + "/osloadr.bin";
    std::ifstream f(p, std::ios::binary);
    if (f) {
      f.seekg(0, std::ios::end);
      std::streamoff sz = f.tellg();
      f.seekg(0, std::ios::beg);
      if (sz > 0) {
        std::vector<char> buf((size_t)sz);
        f.read(buf.data(), sz);
        if (dev.write(2ull * kSectorSize, buf.data(), (size_t)sz)) {
          log_info("wrote legacy raw osloadr.bin at LBA2 (%lld bytes)", (long long)sz);
        }
      }
    }
  }

  if (isVhd) {
    if (!writeVhdFooter(dev, diskBytes, cfg.reproducible, err)) return false;
  }
  if (!dev.flush()) { err = "flush failed"; return false; }
  return true;
}

int main(int argc, char** argv) {
  if (argc < 2) { usage(); return 1; }
  Config cfg;
  std::string cmd = argv[1];

  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    auto need = [&](const char* name) -> std::string {
      if (i + 1 >= argc) { fprintf(stderr, "missing value for %s\n", name); exit(2); }
      return argv[++i];
    };
    if (a == "--out" || a == "-o") cfg.out = need("--out");
    else if (a == "--size" || a == "-s") { bool ok; cfg.sizeBytes = parseSize(need("--size"), ok); if (!ok) { fprintf(stderr, "bad size\n"); return 2; } }
    else if (a == "--device" || a == "--disk") cfg.device = need("--device");
    else if (a == "--src") cfg.srcDir = need("--src");
    else if (a == "--bootsect") cfg.bootsectPath = need("--bootsect");
    else if (a == "--part-offset") cfg.partOffset = (uint32_t)strtoul(need("--part-offset").c_str(), nullptr, 0);
    else if (a == "--label") cfg.label = need("--label");
    else if (a == "--volume-id") cfg.volumeId = (uint32_t)strtoul(need("--volume-id").c_str(), nullptr, 0);
    else if (a == "--log") log_set_file(need("--log"));
    else if (a == "--force") cfg.force = true;
    else if (a == "--dry-run") cfg.dryRun = true;
    else if (a == "--verify") cfg.verify = true;
    else if (a == "--reproducible") cfg.reproducible = true;
    else if (a == "--raw-loader") cfg.rawLoader = true;
    else if (a == "--help" || a == "-h") { usage(); return 0; }
    else {
      // For verify/ls the target file may be a positional argument.
      if (cmd == "verify" || cmd == "ls") {
        if (cfg.out.empty()) { cfg.out = a; continue; }
      }
      fprintf(stderr, "unknown option: %s\n", a.c_str());
      return 2;
    }
  }

  std::string err;

  if (cmd == "list") {
    auto disks = listDisks(err);
    if (disks.empty()) {
      printf("No block devices found. Insert the USB drive and retry.\n");
      printf("If this is a VM, make sure the USB device is passed through to it.\n");
    }
    for (auto& d : disks) {
      printf("%s  %llu MB  %s  %s\n", d.id.c_str(),
             (unsigned long long)(d.sizeBytes / (1024 * 1024)),
             d.removable ? "removable" : "fixed", d.model.c_str());
    }
    if (!err.empty()) { log_error("%s", err.c_str()); return 1; }
    return 0;
  }

  if (cmd == "verify" || cmd == "ls") {
    if (cfg.out.empty()) { fprintf(stderr, "missing image file\n"); return 2; }
    FileBlockDevice dev;
    if (!dev.open(cfg.out, OpenMode::ReadOnly)) { log_error("cannot open %s", cfg.out.c_str()); return 1; }
    bool ok = (cmd == "verify") ? verifyImage(dev, cfg, err) : listImage(dev, err);
    if (!ok) { log_error("%s", err.c_str()); return 1; }
    return 0;
  }

  if (cmd == "vhd" || cmd == "raw") {
    if (cfg.out.empty()) { fprintf(stderr, "--out required\n"); return 2; }
    uint64_t diskBytes = cfg.sizeBytes & ~(uint64_t)(kSectorSize - 1);
    if (diskBytes == 0) { fprintf(stderr, "invalid size\n"); return 2; }
    bool isVhd = (cmd == "vhd");
    FileBlockDevice dev;
    uint64_t container = diskBytes + (isVhd ? 512 : 0);
    if (!dev.open(cfg.out, OpenMode::ReadWriteCreate, diskBytes, container)) {
      log_error("cannot create %s", cfg.out.c_str());
      return 1;
    }
    if (!buildVolume(dev, diskBytes, cfg, isVhd, err)) { log_error("%s", err.c_str()); return 1; }
    if (cfg.verify) {
      if (!verifyImage(dev, cfg, err)) { log_error("%s", err.c_str()); return 1; }
    }
    dev.close();
    log_info("created %s", cfg.out.c_str());
    return 0;
  }

  if (cmd == "usb") {
    if (cfg.device.empty()) { fprintf(stderr, "--disk/--device required\n"); return 2; }
    auto dev = openDisk(cfg.device, cfg.force, err);
    if (!dev) { log_error("%s", err.c_str()); return 1; }
    uint64_t diskBytes = dev->sizeBytes();
    if (!confirmTarget(cfg, dev->name() + " (" + std::to_string(diskBytes / (1024 * 1024)) + " MB)")) {
      fprintf(stderr, "aborted\n");
      return 1;
    }
    if (!buildVolume(*dev, diskBytes, cfg, false, err)) { log_error("%s", err.c_str()); return 1; }
    if (cfg.verify) {
      if (!verifyImage(*dev, cfg, err)) { log_error("%s", err.c_str()); return 1; }
    }
    dev->close();
    log_info("USB media created on %s", cfg.device.c_str());
    return 0;
  }

  usage();
  return 2;
}
