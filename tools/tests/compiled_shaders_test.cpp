// SPDX-License-Identifier: BSD-3-Clause
// "Delete compiled shaders", and the driver's file that belongs to one version of the shaders.
#include <cstdio>
#include <fstream>

#include <rex/graphics/vulkan/pipeline_cache_file.h>

#include "gow2_compiled_shaders.h"

namespace fs = std::filesystem;
namespace cs = rex::glue::compiled_shaders;
namespace pcf = rex::graphics::vulkan::pipeline_cache_file;
static int failures = 0;
#define CHECK(x) ((x) ? void() : (++failures, void(std::printf("FAILED line %d: %s\n", __LINE__, #x))))

int main() {
  const fs::path dir = fs::temp_directory_path() / "gow2_compiled_shaders_test" / "shareable";
  fs::remove_all(dir.parent_path());
  CHECK(!cs::DeleteAtStart(dir));  // a new player has no directory yet
  CHECK(cs::Delete(dir) && fs::exists(dir / cs::kMark));
  CHECK(cs::DeleteAtStart(dir) && !cs::DeleteAtStart(dir));
  const auto write = [&](const char* name) { std::ofstream(dir / name) << "x"; };
  for (const char* name : {"4D53082D.0011223344556677.vkpc", "4D53082D.7766554433221100.vkpc", "4D53082D.xsh",
                           "4D53082D.fbo.signs.vk.xpso", "shader_list.done"})
    write(name);
  CHECK(cs::Delete(dir));
  CHECK(!fs::exists(dir / "4D53082D.0011223344556677.vkpc") && !fs::exists(dir / "4D53082D.7766554433221100.vkpc"));
  write("4D53082D.0011223344556677.vkpc");  // the running game saves once more when it ends
  CHECK(cs::DeleteAtStart(dir) && !fs::exists(dir / "4D53082D.0011223344556677.vkpc"));
  for (const char* name : {"4D53082D.xsh", "4D53082D.fbo.signs.vk.xpso", "shader_list.done"}) CHECK(fs::exists(dir / name));
  write("4D53082D.0011223344556677.vkpc");
  CHECK(!cs::DeleteAtStart(dir) && fs::exists(dir / "4D53082D.0011223344556677.vkpc"));
  fs::remove_all(dir.parent_path());

  pcf::DeviceIdentity device;
  device.vendor_id = 0x5143;
  device.device_id = 0x6050002;
  device.driver_version = 7;
  device.shader_version = 13;
  std::vector<uint8_t> data(64);
  pcf::WriteLittleEndian(data.data(), uint32_t(32));
  pcf::WriteLittleEndian(data.data() + 4, uint32_t(1));
  pcf::WriteLittleEndian(data.data() + 8, device.vendor_id);
  pcf::WriteLittleEndian(data.data() + 12, device.device_id);
  const auto file = pcf::Wrap(device, data.data(), data.size());
  CHECK(pcf::Unwrap(file.data(), file.size(), device).status == pcf::LoadStatus::kOk);
  auto newer = device;
  newer.shader_version = 14;
  CHECK(pcf::Unwrap(file.data(), file.size(), newer).status == pcf::LoadStatus::kOtherShaders);
  CHECK(pcf::FileName("T", newer) == pcf::FileName("T", device));  // replaced, not kept beside the new one
  auto older = device;
  older.shader_version = 0;
  const auto old_file = pcf::Wrap(older, data.data(), data.size());
  CHECK(pcf::Unwrap(old_file.data(), old_file.size(), device).status == pcf::LoadStatus::kOtherShaders);
  std::printf("%d failures\n", failures);
  return failures != 0;
}
