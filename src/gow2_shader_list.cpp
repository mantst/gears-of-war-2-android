// SPDX-License-Identifier: BSD-3-Clause

#include "gow2_shader_list.h"

#if defined(__ANDROID__)

#include <chrono>

#define XXH_INLINE_ALL
#include <xxhash.h>

#include <rex/logging.h>
#include <rex/system/lzx.h>

#include "gow2_compiled_shaders.h"
#include "gow2_shader_list_store.h"

// src/data/shader_list.bin, made by tools/shader_list.
__asm__(
    ".section .rodata.gow2_shader_list,\"a\",%progbits\n"
    ".balign 16\n"
    ".hidden gow2_shader_list_begin\n.global gow2_shader_list_begin\ngow2_shader_list_begin:\n"
    ".incbin \"data/shader_list.bin\"\n"
    ".hidden gow2_shader_list_end\n.global gow2_shader_list_end\ngow2_shader_list_end:\n"
    ".previous\n");
extern "C" const uint8_t gow2_shader_list_begin[], gow2_shader_list_end[];

namespace rex::glue {

void PrepareShaderList(const std::filesystem::path& game_dir, const std::filesystem::path& cache_dir) {
  const auto start = std::chrono::steady_clock::now();
  const shader_list::Result result = shader_list::Store(
      gow2_shader_list_begin, size_t(gow2_shader_list_end - gow2_shader_list_begin), game_dir,
      cache_dir / "shaders" / "shareable", [](const uint8_t* data, size_t size) { return XXH3_64bits(data, size); },
      [](const uint8_t* data, size_t size, uint8_t* to, size_t unpacked) {
        return lzx_decompress(data, size, to, unpacked, 0x20000, nullptr, 0) == 0;
      });
  const auto ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
  if (!result.error.empty()) {
    REXLOG_WARN("SHADERLIST {}; shaders are prepared while playing", result.error);
  } else if (result.changed) {
    REXLOG_INFO("SHADERLIST {} shaders found in the game files and {} pipelines added in {} ms ({} shaders not found)",
                result.shaders_added, result.pipelines_added, ms, result.shaders_missing);
  } else {
    REXLOG_INFO("SHADERLIST done before ({} ms)", ms);
  }
}

namespace {
std::filesystem::path g_shader_dir;
}

void SetShaderCacheDir(const std::filesystem::path& cache_dir) { g_shader_dir = cache_dir / "shaders" / "shareable"; }

bool DeleteCompiledShaders() {
  const bool ok = !g_shader_dir.empty() && compiled_shaders::Delete(g_shader_dir);
  REXLOG_INFO("SHADERLIST compiled shaders deleted by the player: {}", ok);
  return ok;
}

void DeleteCompiledShadersAtStart() {
  if (!g_shader_dir.empty() && compiled_shaders::DeleteAtStart(g_shader_dir))
    REXLOG_INFO("SHADERLIST compiled shaders deleted before this start");
}

}  // namespace rex::glue

#endif
