// Damaged shader storage: bounded reading, the count of died starts, the list's mark. No Vulkan, no game data.
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <string>

#include <rex/graphics/vulkan/shader_storage_guard.h>

#include "gow2_shader_list_store.h"

namespace guard = rex::graphics::vulkan::shader_storage_guard;
namespace list_store = rex::glue::shader_list;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (++failures, void(std::printf("FAILED line %d: %s\n", __LINE__, #x))))

#pragma pack(push, 1)
struct Record {  // as VulkanPipelineCache::ShaderStoredHeader
  uint64_t ucode_data_hash;
  uint32_t ucode_dword_count : 31;
  uint32_t type : 1;
};
#pragma pack(pop)

static uint64_t Hash(const void* data, size_t size) {
  uint64_t hash = 14695981039346656037ull;
  const auto* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
  return hash;
}

static void Write(const fs::path& path, const std::vector<uint8_t>& data) {
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), data.size());
}

static void AddRecord(std::vector<uint8_t>& to, uint32_t dwords, uint32_t seed) {
  std::vector<uint32_t> code(dwords);
  for (uint32_t i = 0; i < dwords; ++i) code[i] = seed * 31 + i;
  Record record = {Hash(code.data(), dwords * 4), dwords, seed & 1};
  const auto* head = reinterpret_cast<const uint8_t*>(&record);
  const auto* body = reinterpret_cast<const uint8_t*>(code.data());
  to.insert(to.end(), head, head + sizeof(record));
  to.insert(to.end(), body, body + dwords * 4);
}

struct Read {
  uint64_t valid;
  size_t records;
};
static Read ReadShaders(const fs::path& path) {
  std::FILE* file = std::fopen(path.c_str(), "rb");
  uint8_t head[8];
  Read result = {0, 0};
  if (std::fread(head, 1, 8, file) == 8) {
    result.valid = guard::ReadShaderRecords<Record>(
        file, 8, fs::file_size(path), [](const uint32_t* d, size_t s) { return Hash(d, s); },
        [&](const Record&, const uint32_t*, uint64_t) { ++result.records; });
  }
  std::fclose(file);
  return result;
}

int main() {
  const fs::path root = fs::temp_directory_path() / "gow2_shader_storage_test";
  fs::remove_all(root);
  fs::create_directories(root);
  const fs::path xsh = root / "test.xsh";

  std::vector<uint8_t> good = {'X', 'E', 'S', 'H', 1, 2, 3, 4};
  std::vector<size_t> ends;
  for (uint32_t i = 0; i < 5; ++i) AddRecord(good, 10 + i, i), ends.push_back(good.size());

  Write(xsh, good);
  Read read = ReadShaders(xsh);
  CHECK(read.records == 5 && read.valid == good.size());

  // An impossible length at the end: 31 bits of ones, nothing behind it.
  std::vector<uint8_t> bad = good;
  Record huge = {0, 0x7FFFFFFF, 1};
  bad.insert(bad.end(), reinterpret_cast<uint8_t*>(&huge), reinterpret_cast<uint8_t*>(&huge) + sizeof(huge));
  Write(xsh, bad);
  read = ReadShaders(xsh);
  CHECK(read.records == 5 && read.valid == good.size());
  // A length that fits the file but is above what a shader can be.
  bad = good;
  huge.ucode_dword_count = guard::kMaxShaderDwords + 1;
  huge.ucode_data_hash = 0;
  bad.insert(bad.end(), reinterpret_cast<uint8_t*>(&huge), reinterpret_cast<uint8_t*>(&huge) + sizeof(huge));
  bad.resize(bad.size() + (guard::kMaxShaderDwords + 1) * 4);
  Write(xsh, bad);
  CHECK(ReadShaders(xsh).valid == good.size());

  // Cut off anywhere: the whole records before the cut stay.
  bool cuts = true;
  for (size_t cut = 8; cut <= good.size(); ++cut) {
    Write(xsh, std::vector<uint8_t>(good.begin(), good.begin() + cut));
    size_t records = 0, valid = 8;
    for (size_t end : ends) {
      if (end <= cut) ++records, valid = end;
    }
    read = ReadShaders(xsh);
    cuts &= read.records == records && read.valid == valid;
  }
  CHECK(cuts);

  // A wrong hash in the middle ends the reading there.
  bad = good;
  bad[ends[1] + sizeof(Record) + 3] ^= 1;
  Write(xsh, bad);
  read = ReadShaders(xsh);
  CHECK(read.records == 2 && read.valid == ends[1]);

  Write(xsh, {});
  read = ReadShaders(xsh);
  CHECK(read.records == 0 && read.valid == 0);

  // Whole files.
  const auto whole = [&](uint64_t max) {
    std::FILE* file = std::fopen(xsh.c_str(), "rb");
    const auto data = guard::ReadWholeFile(file, max);
    std::fclose(file);
    return data;
  };
  CHECK(whole(100).empty());  // empty file
  Write(xsh, good);
  CHECK(whole(good.size()) == good && whole(good.size() - 1).empty());

  // Speed of the normal path: 3000 shaders of 4 KB.
  std::vector<uint8_t> many(good.begin(), good.begin() + 8);
  for (uint32_t i = 0; i < 3000; ++i) AddRecord(many, 1024, i);
  Write(xsh, many);
  const auto start = std::chrono::steady_clock::now();
  read = ReadShaders(xsh);
  std::printf("3000 records, %zu bytes, read in %lld ms\n", many.size(),
              (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
                  .count());
  CHECK(read.records == 3000 && read.valid == many.size());

  // The counter over several starts.
  const fs::path dir = root / "gow2" / "cache" / "shaders" / "shareable";
  fs::create_directories(dir);
  const char* names[] = {"4D53082D.xsh", "4D53082D.fbo.signs.vk.xpso", "4D53082D.0011223344556677.vkpc",
                         "shader_list.done"};
  const auto fill = [&](const char* text) {
    for (const char* name : names) std::ofstream(dir / name) << text;
  };
  fill("first");
  std::ofstream(root / "gow2" / "save.dat") << "save";
  std::ofstream(dir / "other.txt") << "other";

  // A start that dies never runs the destructor.
  const auto die = [&](bool foreground) {
    auto* attempt = new guard::PreparationAttempt(dir);  // left, as by a dead process
    const bool aside = attempt->set_aside();
    attempt->SetForeground(foreground);
    return aside;
  };
  { guard::PreparationAttempt ok(dir); CHECK(guard::ReadAttempts(dir) == 1 && !ok.set_aside()); }
  CHECK(guard::ReadAttempts(dir) == 0 && !fs::exists(dir / guard::kAttemptsFile));
  CHECK(!die(true) && guard::ReadAttempts(dir) == 1);
  { guard::PreparationAttempt ok(dir); CHECK(!ok.set_aside()); }  // one death, then a good start: forgotten
  CHECK(guard::ReadAttempts(dir) == 0);
  CHECK(!die(true) && !die(false) && guard::ReadAttempts(dir) == 1);  // ended while away: not counted
  {
    guard::PreparationAttempt away(dir);
    away.SetForeground(false);
    CHECK(guard::ReadAttempts(dir) == 1);
    away.SetForeground(true);
    CHECK(guard::ReadAttempts(dir) == 2 && !away.set_aside());
    away.SetForeground(false);
  }
  CHECK(guard::ReadAttempts(dir) == 0);
  CHECK(!die(true) && !die(true) && guard::ReadAttempts(dir) == 2);
  for (const char* name : names) CHECK(fs::exists(dir / name));
  std::ofstream(dir / "4D53082D.xsh.bad") << "older";
  {
    guard::PreparationAttempt third(dir);
    CHECK(third.set_aside() && guard::ReadAttempts(dir) == 1);
  }
  for (int i = 0; i < 3; ++i) {
    std::string text;
    std::ifstream(dir / (std::string(names[i]) + ".bad")) >> text;
    CHECK(!fs::exists(dir / names[i]) && text == "first");
  }
  CHECK(!fs::exists(dir / "shader_list.done") && !fs::exists(dir / guard::kAttemptsFile));
  CHECK(fs::exists(dir / "other.txt") && fs::exists(root / "gow2" / "save.dat"));
  std::ofstream(dir / guard::kAttemptsFile) << "garbage";
  CHECK(guard::ReadAttempts(dir) == 0);

  // On screen or away.
  const fs::path score = root / "score";
  for (const auto& [text, on_screen] : {std::pair{"0\n", true}, {"-800\n", true}, {"100\n", false}, {"905\n", false},
                                        {"", true}}) {
    std::ofstream(score, std::ios::trunc) << text;
    CHECK(guard::IsInForeground(score.c_str()) == on_screen);
  }
  CHECK(guard::IsInForeground((root / "missing").c_str()));

  // The list's mark: a shader of the list is not in the game files.
  fs::create_directories(root / "game");
  const std::vector<uint8_t> shader(40, 7);
  Write(root / "game" / "one.bin", shader);
  std::vector<uint8_t> list;
  const auto add = [&](const void* from, size_t bytes) {
    const auto* p = static_cast<const uint8_t*>(from);
    list.insert(list.end(), p, p + bytes);
  };
  const list_store::Header header = {list_store::kMagic, list_store::kVersion, 7, 2, 2, 0, 0, 40,
                                     {'X', 'E', 'S', 'H'}, {'X', 'E', 'P', 'S'}};
  add(&header, sizeof(header));
  for (const char* name : {"one.bin", "two.bin"}) list.push_back(7), add(name, 7);
  const list_store::Entry entries[] = {{Hash(shader.data(), 40), list_store::kNotPacked, 0, 0, 10, 0, 0},
                                       {Hash(shader.data(), 40) + 1, list_store::kNotPacked, 0, 1, 10, 0, 0}};
  add(entries, sizeof(entries));
  const fs::path store = root / "store";
  int hashed_code = 0;
  const auto run = [&] {
    return list_store::Store(
        list.data(), list.size(), root / "game", store,
        [&](const uint8_t* d, size_t s) {
          hashed_code += s == 40;
          return Hash(d, s);
        },
        [](const uint8_t*, size_t, uint8_t*, size_t) { return false; });
  };
  auto result = run();
  CHECK(result.error.empty() && result.changed && result.shaders_added == 1 && result.shaders_missing == 1);
  CHECK(fs::file_size(store / "shader_list.done") == 16);
  result = run();
  CHECK(!result.changed);  // same files: not looked for again
  Write(root / "game" / "two.bin", shader);  // the game files changed
  result = run();
  CHECK(result.changed && result.shaders_added == 0 && result.shaders_missing == 1);
  CHECK(!run().changed);

  // Marker removed (a damaged file was cut): added again.
  fs::remove(store / "shader_list.done");
  CHECK(run().changed);
  // Oversized or garbage storage does not stop it, and two died starts leave it alone.
  std::ofstream(store / guard::kAttemptsFile) << '2';
  fs::remove(store / "shader_list.done");
  result = run();
  CHECK(!result.changed && !result.error.empty() && !fs::exists(store / "shader_list.done"));
  guard::WriteAttempts(store, 0);
  std::vector<uint8_t> damaged = {'X', 'E', 'S', 'H', 0, 0, 0, 0};
  damaged.resize(20, 0xFF);
  Write(store / "4D53082D.xsh", damaged);
  result = run();
  CHECK(result.error.empty() && result.shaders_added == 1 && fs::file_size(store / "4D53082D.xsh") == 8 + 12 + 40);

  fs::remove_all(root);
  std::printf("shader_storage_test: %d failures\n", failures);
  return failures != 0;
}
