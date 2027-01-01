// SPDX-License-Identifier: BSD-3-Clause
//
// Adds the shaders and pipelines of the list (gow2_shader_list_core.h) to the shader storage of the SDK, reading the
// shaders from the player's game files. The SDK then prepares them all before the game starts.
#pragma once

#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <new>
#include <system_error>
#include <unordered_set>

#include "gow2_shader_list_core.h"

namespace rex::glue::shader_list {

struct Result {
  bool changed = false;
  uint32_t shaders_added = 0, shaders_missing = 0, pipelines_added = 0;
  std::string error;
};

using File = std::unique_ptr<std::FILE, int (*)(std::FILE*)>;
inline File Open(const std::filesystem::path& path, const char* mode) {
#ifdef _WIN32
  return File(_wfopen(path.c_str(), std::wstring(mode, mode + std::strlen(mode)).c_str()), &std::fclose);
#else
  return File(std::fopen(path.c_str(), mode), &std::fclose);
#endif
}

constexpr uint64_t kMaxStoredBytes = 256 << 20;  // far above what the game fills a storage file with

inline std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::vector<uint8_t> data;
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  const File file = Open(path, "rb");
  if (ec || !file || size > kMaxStoredBytes) return data;
  try {
    data.resize(size_t(size));
  } catch (const std::bad_alloc&) {
    return data;
  }
  data.resize(std::fread(data.data(), 1, data.size(), file.get()));
  return data;
}

// Cuts the file after its last whole record and adds the new ones.
inline bool Append(const std::filesystem::path& path, size_t valid, const std::vector<uint8_t>& data) {
  std::error_code ec;
  if (std::filesystem::exists(path, ec)) std::filesystem::resize_file(path, valid, ec);
  if (ec) return false;
  const File file = Open(path, "ab");
  return file && std::fwrite(data.data(), 1, data.size(), file.get()) == data.size() && !std::fflush(file.get());
}

// Hash(data, size) is XXH3_64bits; Unpack is that of PackageReader.
template <typename Hash, typename Unpack>
Result Store(const uint8_t* bytes, size_t size, const std::filesystem::path& game_dir,
             const std::filesystem::path& store_dir, Hash hash, Unpack unpack) {
  Result result;
  List list;
  if (!Parse(bytes, size, list)) {
    result.error = "the list cannot be read";
    return result;
  }
  const Header& h = list.header;
  const std::filesystem::path shader_path = store_dir / "4D53082D.xsh",
                              pipeline_path = store_dir / "4D53082D.fbo.signs.vk.xpso",
                              done_path = store_dir / "shader_list.done";
  std::error_code ec;
  // The SDK's count of starts that ended while the shaders were prepared (shader_storage_guard.h). At two it sets the
  // files aside right after this, so nothing is added to them now.
  const std::vector<uint8_t> attempts = ReadFile(store_dir / "prepare_attempts");
  if (attempts.size() == 1 && attempts[0] >= '2' && attempts[0] <= '9') {
    result.error = "the last two starts ended while the shaders were prepared";
    return result;
  }

  std::map<std::string, std::filesystem::path> files;  // by lower-case name
  const auto lower = [](std::string text) {
    for (char& c : text) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return text;
  };
  bool files_found = false;
  const auto find_files = [&] {
    if (files_found) return;
    files_found = true;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(game_dir, error), end; !error && it != end;
         it.increment(error)) {
      std::error_code file_error;
      if (it->is_regular_file(file_error)) files.emplace(lower(it->path().filename().string()), it->path());
    }
  };
  // Size and time of the packages the list reads from: other game files give another number.
  const auto fingerprint = [&] {
    find_files();
    std::vector<uint64_t> facts;
    for (const std::string& package : list.packages) {
      const auto found = files.find(lower(package));
      std::error_code size_error, time_error;
      uint64_t bytes = 0, time = 0;
      if (found != files.end()) {
        bytes = uint64_t(std::filesystem::file_size(found->second, size_error));
        time = uint64_t(std::filesystem::last_write_time(found->second, time_error).time_since_epoch().count());
      }
      facts.push_back(bytes), facts.push_back(time);
    }
    return uint64_t(hash(reinterpret_cast<const uint8_t*>(facts.data()), facts.size() * sizeof(uint64_t)));
  };

  // A storage file with nothing after its header was started anew, whatever the mark says. Where shaders are missing
  // that can be all there is: the game files are another edition.
  const auto in_place = [](const std::filesystem::path& path, uint64_t header_size, bool some_missing) {
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    return !error && (some_missing || bytes > header_size);
  };
  // The mark is the list's id. Where shaders were missing, their number and the fingerprint of the game files follow:
  // they are looked for again only when the files or the list change.
  const std::vector<uint8_t> done = ReadFile(done_path);
  if ((done.size() == 4 || done.size() == 16) && !std::memcmp(done.data(), &h.id, 4) &&
      in_place(shader_path, 8, done.size() == 16) && in_place(pipeline_path, 12, done.size() == 16)) {
    if (done.size() == 4) return result;
    const uint64_t now = fingerprint();
    if (!std::memcmp(done.data() + 8, &now, 8)) return result;
  }
  std::filesystem::create_directories(store_dir, ec);

  // What the phone has already.
  std::unordered_set<uint64_t> have, have_pipelines;
  size_t shaders_end = 0, pipelines_end = 0;
  // A file that is there but could not be read must not be written over.
  const auto unread = [](const std::filesystem::path& path, const std::vector<uint8_t>& data) {
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    return data.empty() && !error && bytes;
  };
  std::vector<uint8_t> old = ReadFile(shader_path);
  if (unread(shader_path, old)) {
    result.error = "the shader storage cannot be read";
    return result;
  }
  std::vector<uint8_t> new_shaders, new_pipelines;
  if (old.size() >= 8 && !std::memcmp(old.data(), h.shader_header, 8)) {
    shaders_end = 8;
    while (old.size() - shaders_end >= 12) {
      uint64_t key;
      uint32_t bits;
      std::memcpy(&key, &old[shaders_end], 8), std::memcpy(&bits, &old[shaders_end + 8], 4);
      const size_t length = 12 + size_t(bits & 0x7FFFFFFF) * 4;
      if (length > old.size() - shaders_end) break;
      have.insert(key);
      shaders_end += length;
    }
  } else {
    new_shaders.assign(h.shader_header, h.shader_header + 8);
  }
  old = ReadFile(pipeline_path);
  if (unread(pipeline_path, old)) {
    result.error = "the shader storage cannot be read";
    return result;
  }
  if (old.size() >= 12 && !std::memcmp(old.data(), h.pipeline_header, 12)) {
    pipelines_end = old.size() - (old.size() - 12) % h.pipeline_size;
    for (size_t at = 12; at < pipelines_end; at += h.pipeline_size) {
      uint64_t key;
      std::memcpy(&key, &old[at], 8);
      have_pipelines.insert(key);
    }
  } else {
    new_pipelines.assign(h.pipeline_header, h.pipeline_header + 12);
  }

  find_files();
  std::vector<uint8_t> code;
  size_t word = 0;
  for (size_t i = 0; i < list.shaders.size();) {
    const uint16_t package = list.shaders[i].package;
    const auto path = files.find(lower(list.packages[package]));
    const File file = path != files.end() ? Open(path->second, "rb") : File(nullptr, &std::fclose);
    PackageReader reader(
        [&](uint64_t at, size_t bytes, uint8_t* to) {
          return file && !std::fseek(file.get(), long(at), SEEK_SET) &&
                 std::fread(to, 1, bytes, file.get()) == bytes;
        },
        unpack);
    for (; i < list.shaders.size() && list.shaders[i].package == package; ++i) {
      const Entry& e = list.shaders[i];
      const Word* words = list.words.data() + word;
      word += e.words;
      const uint64_t key = e.hash;  // the entry is packed
      if (have.count(key)) continue;
      code.resize(size_t(e.dwords) * 4);
      if (!reader.Get(e.chunk, e.offset, uint32_t(code.size()), code.data()) || !SetWords(code, words, e.words) ||
          hash(code.data(), code.size()) != key) {
        ++result.shaders_missing;  // another edition of the game, or a changed file
        continue;
      }
      const uint32_t bits = e.dwords | uint32_t(e.pixel) << 31;
      const auto add = [&](const void* from, size_t bytes) {
        const uint8_t* p = static_cast<const uint8_t*>(from);
        new_shaders.insert(new_shaders.end(), p, p + bytes);
      };
      add(&key, 8), add(&bits, 4), add(code.data(), code.size());
      have.insert(key);
      ++result.shaders_added;
    }
  }
  for (uint32_t i = 0; i < h.pipelines; ++i) {
    const uint8_t* record = list.pipelines + size_t(i) * h.pipeline_size;
    uint64_t key, vertex, pixel;
    std::memcpy(&key, record, 8), std::memcpy(&vertex, record + 8, 8), std::memcpy(&pixel, record + 24, 8);
    if (have_pipelines.count(key) || !have.count(vertex) || (pixel && !have.count(pixel))) continue;
    new_pipelines.insert(new_pipelines.end(), record, record + h.pipeline_size);
    ++result.pipelines_added;
  }
  if (!Append(shader_path, shaders_end, new_shaders) || !Append(pipeline_path, pipelines_end, new_pipelines)) {
    result.error = "the shader storage cannot be written";
    return result;
  }
  result.changed = true;
  // Last, so that a start that was cut short is made good by the next one.
  std::vector<uint8_t> mark_data(result.shaders_missing ? 16 : 4);
  std::memcpy(mark_data.data(), &h.id, 4);
  if (result.shaders_missing) {
    const uint64_t now = fingerprint();
    std::memcpy(&mark_data[4], &result.shaders_missing, 4);
    std::memcpy(&mark_data[8], &now, 8);
  }
  const File mark = Open(done_path, "wb");
  if (mark) std::fwrite(mark_data.data(), 1, mark_data.size(), mark.get());
  return result;
}

}  // namespace rex::glue::shader_list
