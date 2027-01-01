// SPDX-License-Identifier: BSD-3-Clause
// LZX from memory to memory with libmspack, for the PC tools (the game uses the SDK's lzx_decompress).
#pragma once

#include <algorithm>
#include <cstdlib>
#include <cstring>

extern "C" {
#include <mspack.h>
#include <lzx.h>
}

struct LzxMemory {
  const uint8_t* in;
  uint8_t* out;
  size_t size, at;
};

inline bool UnpackLzx(const uint8_t* data, size_t size, uint8_t* to, size_t unpacked) {
  mspack_system system = {};
  system.read = [](mspack_file* f, void* to, int bytes) {
    auto* m = reinterpret_cast<LzxMemory*>(f);
    const size_t part = std::min(size_t(bytes), m->size - m->at);
    memcpy(to, m->in + m->at, part);
    m->at += part;
    return int(part);
  };
  system.write = [](mspack_file* f, void* from, int bytes) {
    auto* m = reinterpret_cast<LzxMemory*>(f);
    const size_t part = std::min(size_t(bytes), m->size - m->at);
    memcpy(m->out + m->at, from, part);
    m->at += part;
    return int(part);
  };
  system.alloc = [](mspack_system*, size_t bytes) { return calloc(bytes, 1); };
  system.free = [](void* p) { free(p); };
  system.copy = [](void* from, void* to, size_t bytes) { memcpy(to, from, bytes); };
  LzxMemory in = {data, nullptr, size, 0}, out = {nullptr, to, unpacked, 0};
  lzxd_stream* stream = lzxd_init(&system, reinterpret_cast<mspack_file*>(&in), reinterpret_cast<mspack_file*>(&out), 17,
                                  0, 0x8000, off_t(unpacked), 0);
  if (!stream) return false;
  const int error = lzxd_decompress(stream, off_t(unpacked));
  lzxd_free(stream);
  return !error && out.at == unpacked;
}
