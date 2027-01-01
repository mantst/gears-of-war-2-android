// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// While the graphics library works out an ambient occlusion of its own (vulkan_host_ao), the game leaves out all steps
// of its effect except the last draw, the one that darkens the scene; the graphics library replaces that one.
#include <atomic>
#include <string_view>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc.h>

#include "gow2_guest.h"
#include "gow2_hidden_objects.h"

namespace rex::glue::hidden_objects {

bool HostAmbientOcclusion() {
  static std::atomic<bool> on{false};
  static const bool followed = [] {
    rex::cvar::RegisterChangeCallback("vulkan_host_ao", [](std::string_view, std::string_view) {
      on = rex::cvar::Query<bool>("vulkan_host_ao");
    });
    on = rex::cvar::Query<bool>("vulkan_host_ao");
    return true;
  }();
  return followed && on.load(std::memory_order_relaxed);
}

}  // namespace rex::glue::hidden_objects

REX_EXTERN(__imp__sub_826F6040);
REX_EXTERN(__imp__sub_826F6C20);
REX_EXTERN(__imp__sub_826F6FD0);
REX_EXTERN(__imp__sub_826F8B38);

// Marks the pixels that something moving has uncovered. Returns whether it did.
REX_HOOK_RAW(sub_826F6040) {
  if (rex::glue::hidden_objects::HostAmbientOcclusion()) {
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_826F6040(ctx, base);
}

// Works out the occlusion.
REX_HOOK_RAW(sub_826F6C20) {
  if (!rex::glue::hidden_objects::HostAmbientOcclusion()) __imp__sub_826F6C20(ctx, base);
}

// Smooths it, once per direction.
REX_HOOK_RAW(sub_826F6FD0) {
  if (!rex::glue::hidden_objects::HostAmbientOcclusion()) __imp__sub_826F6FD0(ctx, base);
}

// Mixes it with earlier frames.
REX_HOOK_RAW(sub_826F8B38) {
  if (!rex::glue::hidden_objects::HostAmbientOcclusion()) __imp__sub_826F8B38(ctx, base);
}
