// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <filesystem>

namespace rex::glue {

// Finds the known shaders in the game files once, so that they are all prepared before the first game and not while
// playing. Call it before the SDK opens its shader storage.
void PrepareShaderList(const std::filesystem::path& game_dir, const std::filesystem::path& cache_dir);

// Where the game keeps its shaders, for the two below. Known before the launcher opens.
void SetShaderCacheDir(const std::filesystem::path& cache_dir);
// For the menu: deletes what the drivers built; the next start builds it again. False if that was not possible.
bool DeleteCompiledShaders();
// Before the SDK opens its shader storage: finishes what the player asked for while a game was running.
void DeleteCompiledShadersAtStart();

}  // namespace rex::glue
