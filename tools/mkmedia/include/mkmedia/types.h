// mkmedia - HelloX boot media builder
// Common types and little-endian helpers.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

namespace mkmedia {

constexpr uint32_t kSectorSize = 512;

inline uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const uint8_t* p) {
  return (uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24));
}
inline uint64_t rd64(const uint8_t* p) {
  return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}
inline void wr16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8); }
inline void wr32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
  p[2] = (uint8_t)((v >> 16) & 0xFF); p[3] = (uint8_t)((v >> 24) & 0xFF);
}
inline void wr64(uint8_t* p, uint64_t v) { wr32(p, (uint32_t)v); wr32(p + 4, (uint32_t)(v >> 32)); }

uint32_t crc32(const void* data, size_t len, uint32_t seed = 0);

// SHA-256 (used for release-image digests).
std::string sha256_hex(const void* data, size_t len);
// Streaming helpers for large files.
struct Sha256 {
  uint32_t h[8];
  uint64_t total;
  uint8_t buf[64];
  size_t buflen;
  Sha256();
  void update(const void* data, size_t len);
  std::string final_hex();
};

std::string to_lower(std::string s);
bool iequals_ascii(const std::string& a, const std::string& b);
std::string trim(const std::string& s);

}  // namespace mkmedia
