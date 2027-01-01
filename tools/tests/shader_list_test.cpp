// SPDX-License-Identifier: BSD-3-Clause
// The shader list on made-up data (no game data, no SDK).
#include <cstdlib>

#include "../../src/gow2_shader_list_store.h"

using namespace rex::glue::shader_list;

#define CHECK(x) \
  if (!(x)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), std::exit(1)

static uint64_t Hash(const uint8_t* data, size_t size) {
  uint64_t hash = 14695981039346656037ull;
  for (size_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * 1099511628211ull;
  return hash;
}
static bool Copy(const uint8_t* data, size_t size, uint8_t* to, size_t unpacked) {
  if (size != unpacked) return false;
  std::memcpy(to, data, size);
  return true;
}
template <typename T>
static void Add(std::vector<uint8_t>& to, const T& value) {
  const auto* p = reinterpret_cast<const uint8_t*>(&value);
  to.insert(to.end(), p, p + sizeof(value));
}
static void AddBig(std::vector<uint8_t>& to, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) to.push_back(uint8_t(value >> shift));
}
static void Write(const std::filesystem::path& path, const std::vector<uint8_t>& data) {
  const File file = Open(path, "wb");
  CHECK(file && std::fwrite(data.data(), 1, data.size(), file.get()) == data.size());
}

int main() {
  const auto root = std::filesystem::temp_directory_path() / "gow2_shader_list_test";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "game" / "Cooked");

  // A package with one chunk of two blocks; the shader lies across them.
  std::vector<uint8_t> content(kBlockSize + 1000);
  for (size_t i = 0; i < content.size(); ++i) content[i] = uint8_t(i * 7 + (i >> 9));
  std::vector<uint8_t> frames[2];
  for (int b = 0; b < 2; ++b) {
    size_t at = size_t(b) * kBlockSize, left = b ? 1000 : kBlockSize;
    while (left) {
      const size_t part = std::min(left, size_t(0x8000));
      if (part < 0x8000) frames[b].insert(frames[b].end(), {0xFF, uint8_t(part >> 8), uint8_t(part)});
      frames[b].insert(frames[b].end(), {uint8_t(part >> 8), uint8_t(part)});
      frames[b].insert(frames[b].end(), content.begin() + at, content.begin() + at + part);
      at += part, left -= part;
    }
  }
  std::vector<uint8_t> package(5, 0);
  AddBig(package, kChunkMagic), AddBig(package, kBlockSize);
  AddBig(package, uint32_t(frames[0].size() + frames[1].size())), AddBig(package, uint32_t(content.size()));
  for (int b = 0; b < 2; ++b) AddBig(package, uint32_t(frames[b].size())), AddBig(package, b ? 1000 : kBlockSize);
  for (const auto& f : frames) package.insert(package.end(), f.begin(), f.end());
  Write(root / "game" / "Cooked" / "ONE.xxx", package);

  std::vector<uint8_t> vertex(content.begin() + kBlockSize - 20, content.begin() + kBlockSize + 20);
  const Word word = {3, 0x01020304};
  CHECK(SetWords(vertex, &word, 1) && vertex[12] == 1 && vertex[15] == 4);
  const Word outside = {10, 0};
  CHECK(!SetWords(vertex, &outside, 1));
  const std::vector<uint8_t> pixel(content.begin() + 100, content.begin() + 148);
  const uint64_t vertex_hash = Hash(vertex.data(), vertex.size()), pixel_hash = Hash(pixel.data(), pixel.size());

  const uint32_t record_size = 50;
  std::vector<uint8_t> list;
  Header header = {kMagic, kVersion, 77, 2, 3, 1, 3, record_size, {1, 2, 3}, {4, 5, 6}};
  Add(list, header);
  for (const char* name : {"One.xxx", "Two.xxx"}) list.push_back(7), list.insert(list.end(), name, name + 7);
  Add(list, Entry{pixel_hash, 5, 100, 0, 12, 1, 0});
  Add(list, Entry{vertex_hash, 5, kBlockSize - 20, 0, 10, 0, 1});
  Add(list, Entry{99, kNotPacked, 0, 1, 10, 0, 0});  // in a file that is not there
  Add(list, word);
  const uint64_t used[3][2] = {{vertex_hash, pixel_hash}, {vertex_hash, 0}, {99, pixel_hash}};
  for (uint64_t i = 0; i < 3; ++i) {
    Add(list, i + 1), Add(list, used[i][0]), Add(list, uint64_t(0)), Add(list, used[i][1]);
    list.resize(list.size() + record_size - 32);
  }
  List parsed;
  CHECK(Parse(list.data(), list.size(), parsed));
  for (size_t cut = 0; cut < list.size(); ++cut) {
    List part;
    CHECK(!Parse(list.data(), cut, part));
  }

  const auto store = root / "cache";
  const auto run = [&] { return Store(list.data(), list.size(), root / "game", store, Hash, Copy); };
  Result r = run();
  CHECK(r.error.empty() && r.changed && r.shaders_added == 2 && r.shaders_missing == 1 && r.pipelines_added == 2);
  const auto shaders = ReadFile(store / "4D53082D.xsh"), pipelines = ReadFile(store / "4D53082D.fbo.signs.vk.xpso");
  CHECK(shaders.size() == 8 + 12 + 48 + 12 + 40 && !std::memcmp(&shaders[8 + 12 + 48 + 12], vertex.data(), 40));
  CHECK(pipelines.size() == 12 + 2 * record_size);
  CHECK(!run().changed);

  // Cut short while writing: the next start makes it good.
  std::filesystem::remove(store / "shader_list.done");
  std::filesystem::resize_file(store / "4D53082D.xsh", shaders.size() - 3);
  std::filesystem::resize_file(store / "4D53082D.fbo.signs.vk.xpso", pipelines.size() - 3);
  r = run();
  CHECK(r.shaders_added == 1 && r.pipelines_added == 1);
  CHECK(ReadFile(store / "4D53082D.xsh") == shaders && ReadFile(store / "4D53082D.fbo.signs.vk.xpso") == pipelines);

  // The SDK started the storage anew, but the mark is still there.
  std::filesystem::resize_file(store / "shader_list.done", 4);  // the mark of a list with nothing missing
  std::filesystem::resize_file(store / "4D53082D.xsh", 8);
  std::filesystem::resize_file(store / "4D53082D.fbo.signs.vk.xpso", 12);
  r = run();
  CHECK(r.changed && ReadFile(store / "4D53082D.xsh") == shaders);
  CHECK(ReadFile(store / "4D53082D.fbo.signs.vk.xpso") == pipelines && !run().changed);

  // Another edition of the game: nothing wrong is stored.
  std::filesystem::remove_all(store);
  package[package.size() - 990] ^= 1, package[300] ^= 1;
  std::filesystem::remove(root / "game" / "Cooked" / "ONE.xxx");
  Write(root / "game" / "Cooked" / "One.xxx", package);
  r = run();
  CHECK(r.error.empty() && r.shaders_added + r.shaders_missing == 3 && r.pipelines_added <= 1);
  std::filesystem::remove_all(root);
  std::puts("shader_list_test: ok");
}
