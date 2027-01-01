// SPDX-License-Identifier: BSD-3-Clause
// merge_stores <out> <in> [<in> ...]
// Joins the shader storage of several phones: <in>.xsh and <in>.xpso (4D53082D.fbo.signs.vk.xpso) into <out>.xsh and
// <out>.xpso. Build: g++ -std=c++20 -I<sdk>/thirdparty/xxHash merge_stores.cpp
//
// Pipelines stored before the app knew vulkan_specialize_vertex_endian have that bit clear and are not used any more.
// They get it here when the vertex shader is known to be used with it.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#define XXH_INLINE_ALL
#include <xxhash.h>

constexpr size_t kRecord = 98, kEndianByte = 49;  // of PipelineStoredDescription in the SDK's pipeline_cache.h
constexpr uint8_t kEndianBit = 0x20;

static std::string Read(const std::string& path) {
  std::string data;
  if (FILE* f = fopen(path.c_str(), "rb")) {
    char part[65536];
    for (size_t n; (n = fread(part, 1, sizeof(part), f)) > 0;) data.append(part, n);
    fclose(f);
  }
  return data;
}

int main(int argc, char** argv) {
  std::string shader_head, pipeline_head;
  std::map<std::string, std::string> shaders;
  std::vector<std::string> records;
  std::set<std::string> with_bit;  // vertex shaders
  for (int i = 2; i < argc; ++i) {
    const std::string s = Read(std::string(argv[i]) + ".xsh"), p = Read(std::string(argv[i]) + ".xpso");
    if (s.size() < 8 || p.size() < 12 || (p.size() - 12) % kRecord) return fprintf(stderr, "%s: bad file\n", argv[i]), 1;
    if (i == 2) shader_head = s.substr(0, 8), pipeline_head = p.substr(0, 12);
    if (s.substr(0, 8) != shader_head || p.substr(0, 12) != pipeline_head) return fprintf(stderr, "versions differ\n"), 1;
    for (size_t at = 8; at + 12 <= s.size();) {
      uint32_t bits;
      memcpy(&bits, &s[at + 8], 4);
      const size_t size = 12 + size_t(bits & 0x7FFFFFFF) * 4;
      shaders.emplace(s.substr(at, 8), s.substr(at, size));
      at += size;
    }
    for (size_t at = 12; at < p.size(); at += kRecord) {
      records.push_back(p.substr(at, kRecord));
      if (records.back()[kEndianByte] & kEndianBit) with_bit.insert(records.back().substr(8, 8));
    }
  }
  std::map<std::string, std::string> pipelines;
  size_t updated = 0;
  for (std::string& r : records) {
    uint64_t hash = XXH3_64bits(&r[8], kRecord - 8);
    if (memcmp(&hash, &r[0], 8)) return fprintf(stderr, "bad record\n"), 1;
    if (!(r[kEndianByte] & kEndianBit) && with_bit.count(r.substr(8, 8))) {
      r[kEndianByte] = char(r[kEndianByte] | kEndianBit), ++updated;
      hash = XXH3_64bits(&r[8], kRecord - 8);
      memcpy(&r[0], &hash, 8);
    }
    pipelines.emplace(r.substr(0, 8), r);
  }
  FILE* s = fopen((std::string(argv[1]) + ".xsh").c_str(), "wb");
  FILE* p = fopen((std::string(argv[1]) + ".xpso").c_str(), "wb");
  if (!s || !p) return 1;
  fwrite(shader_head.data(), 1, 8, s), fwrite(pipeline_head.data(), 1, 12, p);
  for (const auto& [key, data] : shaders) fwrite(data.data(), 1, data.size(), s);
  for (const auto& [key, data] : pipelines) fwrite(data.data(), 1, data.size(), p);
  fclose(s), fclose(p);
  printf("%zu shaders, %zu pipelines (%zu read, %zu updated, vertex shaders with the bit: %zu)\n", shaders.size(),
         pipelines.size(), records.size(), updated, with_bit.size());
}
