// SPDX-License-Identifier: BSD-3-Clause
// find_shaders <known.xsh> <file with one game file path per line>
// Prints every place where a known shader lies in the player's own packages, one per line:
//   hash pixel dwords different-words package chunk offset [index:value ...]
// Build: g++ -O3 -I<sdk>/thirdparty/libmspack/libmspack/mspack find_shaders.cpp lzxd.o -lpthread
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "../../src/gow2_shader_list_core.h"
#include "lzx_memory.h"

using namespace rex::glue::shader_list;

static std::vector<uint8_t> ReadAll(const char* path) {
  std::vector<uint8_t> data;
  if (FILE* f = fopen(path, "rb")) {
    fseek(f, 0, SEEK_END);
    data.resize(size_t(ftell(f)));
    fseek(f, 0, SEEK_SET);
    if (fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
    fclose(f);
  }
  return data;
}

struct Known {
  uint64_t hash;
  bool pixel;
  uint32_t size;
  const uint8_t* code;
};

int main(int argc, char** argv) {
  if (argc < 3) return 1;
  const std::vector<uint8_t> store = ReadAll(argv[1]), names = ReadAll(argv[2]);
  std::vector<Known> known;
  for (size_t at = 8; at + 12 <= store.size();) {
    uint64_t hash;
    uint32_t bits;
    memcpy(&hash, &store[at], 8), memcpy(&bits, &store[at + 8], 4);
    const uint32_t size = (bits & 0x7FFFFFFF) * 4;
    if (at + 12 + size > store.size()) break;
    if (size >= 24) known.push_back({hash, bits >> 31 != 0, size, &store[at + 12]});
    at += 12 + size;
  }
  std::vector<std::string> files(1);
  for (uint8_t c : names) {
    if (c == '\n') files.emplace_back();
    else if (c != '\r') files.back() += char(c);
  }
  // The start of a vertex shader is changed by the game, so look for the last instructions.
  std::unordered_multimap<uint64_t, uint32_t> tails;
  std::vector<bool> maybe(1 << 22);
  const auto slot = [](uint64_t key) { return (key * 0x9E3779B97F4A7C15ull) >> 42; };
  for (uint32_t i = 0; i < known.size(); ++i) {
    uint64_t key;
    memcpy(&key, known[i].code + known[i].size - 24, 8);
    tails.emplace(key, i), maybe[slot(key)] = true;
  }
  std::mutex mutex;
  std::atomic<size_t> next{0};
  std::vector<std::thread> threads;
  for (unsigned t = 0; t < std::max(2u, std::thread::hardware_concurrency()) - 1; ++t) {
    threads.emplace_back([&] {
      for (size_t f; (f = next++) < files.size();) {
        const std::vector<uint8_t> file = ReadAll(files[f].c_str());
        const std::string name = files[f].substr(files[f].find_last_of("/\\") + 1);
        std::string lines;
        const auto search = [&](const std::vector<uint8_t>& data, uint32_t chunk) {
          std::unordered_map<uint32_t, std::pair<uint32_t, size_t>> best;  // shader -> different words, offset
          for (size_t p = 0; p + 24 <= data.size(); ++p) {
            uint64_t key;
            memcpy(&key, &data[p], 8);
            if (!maybe[slot(key)]) continue;
            const auto range = tails.equal_range(key);
            for (auto it = range.first; it != range.second; ++it) {
              const Known& k = known[it->second];
              if (p + 24 < k.size) continue;
              const uint8_t* at = &data[p + 24 - k.size];
              uint32_t different = 0;
              for (uint32_t w = 0; w < k.size; w += 4) different += memcmp(at + w, k.code + w, 4) != 0;
              const auto [found, added] = best.try_emplace(it->second, different, p + 24 - k.size);
              if (!added && different < found->second.first) found->second = {different, p + 24 - k.size};
            }
          }
          for (const auto& [index, place] : best) {
            const Known& k = known[index];
            if (place.first * 2 > k.size / 4 || (k.pixel && place.first)) continue;
            char text[96];
            snprintf(text, sizeof(text), "%016llX %d %u %u %s %u %zu", (unsigned long long)k.hash, k.pixel, k.size / 4,
                     place.first, name.c_str(), chunk, place.second);
            lines += text;
            for (uint32_t w = 0; w < k.size && place.first; w += 4) {
              if (!memcmp(&data[place.second + w], k.code + w, 4)) continue;
              snprintf(text, sizeof(text), " %u:%08X", w / 4, ReadBig(k.code + w));
              lines += text;
            }
            lines += '\n';
          }
        };
        bool packed = false;
        const auto read = [&](uint64_t at, size_t size, uint8_t* to) {
          if (at > file.size() || size > file.size() - at) return false;
          memcpy(to, &file[at], size);
          return true;
        };
        for (size_t p = 0; p + 16 <= file.size(); ++p) {
          if (file[p] != 0x9E || ReadBig(&file[p]) != kChunkMagic || ReadBig(&file[p + 4]) != kBlockSize) continue;
          PackageReader reader(read, UnpackLzx);
          std::vector<uint8_t> data(std::min(ReadBig(&file[p + 12]), 0x20000000u));
          if (data.empty() || !reader.Get(uint32_t(p), 0, uint32_t(data.size()), data.data())) continue;
          packed = true;
          search(data, uint32_t(p));
        }
        if (!packed) search(file, kNotPacked);
        std::lock_guard<std::mutex> lock(mutex);
        fputs(lines.c_str(), stdout);
      }
    });
  }
  for (std::thread& t : threads) t.join();
}
