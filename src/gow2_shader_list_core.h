// SPDX-License-Identifier: BSD-3-Clause
//
// The list of the shaders the game needs: where each one lies in the player's own game files, and the pipelines they are
// used in. It holds no shader: the code is read from the player's files (src/gow2_shader_list.cpp). Made by
// tools/shader_list.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace rex::glue::shader_list {

constexpr uint32_t kMagic = 0x4C533247;  // "G2SL"
constexpr uint32_t kVersion = 1;
constexpr uint32_t kChunkMagic = 0x9E2A83C1;
constexpr uint32_t kBlockSize = 0x20000;
constexpr uint32_t kNotPacked = 0xFFFFFFFF;

#pragma pack(push, 1)
struct Header {
  uint32_t magic, version, id;  // id changes with the contents
  uint32_t packages, shaders, words, pipelines, pipeline_size;
  uint8_t shader_header[8], pipeline_header[12];  // of the storage files the records belong to
};
struct Entry {
  uint64_t hash;
  uint32_t chunk;   // offset of the packed chunk in the package, kNotPacked for a plain file
  uint32_t offset;  // in the unpacked chunk or the plain file
  uint16_t package;
  uint16_t dwords : 15, pixel : 1;
  uint16_t words;  // the game sets these when it loads a vertex shader (vertex layout)
};
struct Word {
  uint16_t index;
  uint32_t value;
};
#pragma pack(pop)

struct List {
  Header header = {};
  std::vector<std::string> packages;
  std::vector<Entry> shaders;  // sorted by package, chunk and offset
  std::vector<Word> words;     // in the order of the shaders
  const uint8_t* pipelines = nullptr;
};

inline bool Parse(const uint8_t* data, size_t size, List& list) {
  const uint8_t* const end = data + size;
  const auto take = [&](void* to, size_t bytes) {
    if (size_t(end - data) < bytes) return false;
    std::memcpy(to, data, bytes);
    data += bytes;
    return true;
  };
  Header& h = list.header;
  if (!take(&h, sizeof(h)) || h.magic != kMagic || h.version != kVersion || h.packages > 0xFFFF) return false;
  for (uint32_t i = 0; i < h.packages; ++i) {
    uint8_t length;
    if (!take(&length, 1) || size_t(end - data) < length) return false;
    list.packages.emplace_back(reinterpret_cast<const char*>(data), length);
    data += length;
  }
  if (size_t(end - data) / sizeof(Entry) < h.shaders) return false;
  list.shaders.resize(h.shaders);
  if (!take(list.shaders.data(), h.shaders * sizeof(Entry))) return false;
  if (size_t(end - data) / sizeof(Word) < h.words) return false;
  list.words.resize(h.words);
  if (!take(list.words.data(), h.words * sizeof(Word))) return false;
  size_t words = 0;
  for (const Entry& e : list.shaders) {
    if (e.package >= h.packages || !e.dwords) return false;
    words += e.words;
  }
  if (words != h.words || !h.pipeline_size || size_t(end - data) != size_t(h.pipelines) * h.pipeline_size) return false;
  list.pipelines = data;
  return true;
}

inline uint32_t ReadBig(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

// One block of a package: LZX frames, each with its packed size in front (and its unpacked size when it is not 32 KB).
// Leaves only the LZX data.
inline bool JoinFrames(const uint8_t* in, size_t size, size_t unpacked, std::vector<uint8_t>& out) {
  out.clear();
  size_t at = 0;
  while (unpacked) {
    size_t frame = 0x8000, packed;
    if (at + 2 > size) return false;
    if (in[at] == 0xFF) {
      if (at + 5 > size) return false;
      frame = size_t(in[at + 1]) << 8 | in[at + 2];
      packed = size_t(in[at + 3]) << 8 | in[at + 4];
      at += 5;
    } else {
      packed = size_t(in[at]) << 8 | in[at + 1];
      at += 2;
    }
    if (!frame || !packed || packed > size - at) return false;
    out.insert(out.end(), in + at, in + at + packed);
    at += packed;
    unpacked -= std::min(unpacked, frame);
  }
  return true;
}

// Reads pieces of one package. Read(offset, bytes, to) reads the file; Unpack(data, size, to, unpacked) is LZX with a
// 128 KB window. Every block stands alone, so only the blocks that are needed are unpacked.
template <typename Read, typename Unpack>
class PackageReader {
 public:
  PackageReader(Read read, Unpack unpack) : read_(std::move(read)), unpack_(std::move(unpack)) {}

  bool Get(uint32_t chunk, uint32_t offset, uint32_t size, uint8_t* to) {
    if (chunk == kNotPacked) return read_(offset, size, to);
    if (chunk != chunk_ && !OpenChunk(chunk)) return false;
    if (offset > unpacked_ || size > unpacked_ - offset) return false;
    while (size) {
      const uint32_t index = offset / kBlockSize, from = offset % kBlockSize;
      const uint32_t part = std::min(size, kBlockSize - from);
      if (index != block_ && !OpenBlock(index)) return false;
      if (from + part > data_.size()) return false;
      std::memcpy(to, data_.data() + from, part);
      to += part, offset += part, size -= part;
    }
    return true;
  }

 private:
  bool OpenChunk(uint32_t chunk) {
    chunk_ = block_ = kNotPacked;
    uint8_t head[16];
    if (!read_(chunk, sizeof(head), head) || ReadBig(head) != kChunkMagic || ReadBig(head + 4) != kBlockSize) return false;
    unpacked_ = ReadBig(head + 12);
    if (!unpacked_ || unpacked_ > 0x20000000) return false;
    const size_t count = (size_t(unpacked_) + kBlockSize - 1) / kBlockSize;
    std::vector<uint8_t> table(count * 8);
    if (!read_(uint64_t(chunk) + 16, table.size(), table.data())) return false;
    blocks_.clear();
    uint64_t at = uint64_t(chunk) + 16 + table.size();
    for (size_t i = 0; i < count; ++i) {
      const Block block = {at, ReadBig(&table[i * 8]), ReadBig(&table[i * 8 + 4])};
      const uint32_t expected = uint32_t(std::min(size_t(kBlockSize), unpacked_ - i * kBlockSize));
      if (block.unpacked != expected || block.packed > 2 * kBlockSize) return false;
      blocks_.push_back(block);
      at += block.packed;
    }
    chunk_ = chunk;
    return true;
  }

  bool OpenBlock(uint32_t index) {
    block_ = kNotPacked;
    if (index >= blocks_.size()) return false;
    const Block& block = blocks_[index];
    packed_.resize(block.packed);
    data_.resize(block.unpacked);
    if (!read_(block.at, packed_.size(), packed_.data()) ||
        !JoinFrames(packed_.data(), packed_.size(), block.unpacked, joined_) ||
        !unpack_(joined_.data(), joined_.size(), data_.data(), data_.size())) {
      return false;
    }
    block_ = index;
    return true;
  }

  struct Block {
    uint64_t at;
    uint32_t packed, unpacked;
  };
  Read read_;
  Unpack unpack_;
  std::vector<Block> blocks_;
  std::vector<uint8_t> packed_, joined_, data_;
  uint32_t chunk_ = kNotPacked, block_ = kNotPacked, unpacked_ = 0;
};

// Puts in the words the game sets itself. The code stays big-endian, as in the game's memory.
inline bool SetWords(std::vector<uint8_t>& code, const Word* words, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    const size_t at = size_t(words[i].index) * 4;
    if (at + 4 > code.size()) return false;
    for (int b = 0; b < 4; ++b) code[at + b] = uint8_t(words[i].value >> (24 - 8 * b));
  }
  return true;
}

}  // namespace rex::glue::shader_list
