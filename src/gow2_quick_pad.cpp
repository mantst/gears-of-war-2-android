// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Less delay between the gamepad and the game (gow2_quick_pad.h).
#include "gow2_quick_pad.h"

#include <algorithm>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include "gow2_android_devices.h"
#include "gow2_engine_tick.h"
#include "gow2_guest.h"

#if defined(__ANDROID__)
#define GOW2_QUICK_STICKS_DEFAULT true
#else
#define GOW2_QUICK_STICKS_DEFAULT false
#endif
REXCVAR_DEFINE_BOOL(gow2_quick_sticks, GOW2_QUICK_STICKS_DEFAULT, "Input",
                    "Give the game the newest stick position instead of the average since the last frame");
REXCVAR_DEFINE_BOOL(gow2_quick_events, true, "Input",
                    "Android: get stick movement at once instead of with the next screen refresh");

namespace rex::glue::quick_pad {
namespace {

constexpr uint32_t kPoller = 0x83123FC8;  // pointer to the game's pad poller
// In the poller: samples, write index, samples waiting, capacity, lock (its critical section is at +4).
constexpr uint32_t kSamples = 4, kWrite = 12, kCount = 16, kCapacity = 20, kLock = 28;

#if defined(__ANDROID__)
void OnTick(const PPCContext&, uint8_t*) {
  static int applied = -1;
  const int wanted = REXCVAR_GET(gow2_quick_events) ? 1 : 0;
  if (wanted != applied) {
    applied = wanted;
    REXLOG_INFO("QUICKPAD events {}: {}", wanted ? "on" : "off",
                SetQuickPadEvents(wanted != 0) ? "done" : "not available");
  }
}

[[maybe_unused]] const bool kRegistered = (AddEngineTickListener(&OnTick), true);
#endif

}  // namespace
}  // namespace rex::glue::quick_pad

REX_EXTERN(__imp__RtlEnterCriticalSection);
REX_EXTERN(__imp__RtlLeaveCriticalSection);
REX_EXTERN(__imp__sub_827FA238);

// The game's own "input since the last frame": r3 = where the sample goes; returns 0 when there is none.
REX_HOOK_RAW(sub_827FA238) {
  using namespace rex::glue;
  using namespace rex::glue::quick_pad;
  const uint32_t out = ctx.r3.u32;
  const uint32_t poller = guest::LoadU32(base, kPoller);
  if (!poller || !out || !REXCVAR_GET(gow2_quick_sticks)) {
    __imp__sub_827FA238(ctx, base);
    return;
  }
  // The section may be entered again by its owner; the game's function does so itself.
  const auto lr = ctx.lr;
  const uint32_t section = guest::LoadU32(base, poller + kLock) + 4;
  ctx.r3.u64 = section;
  __imp__RtlEnterCriticalSection(ctx, base);
  const uint32_t waiting = guest::LoadU32(base, poller + kCount);
  ctx.r3.u64 = out;
  ctx.lr = lr;
  __imp__sub_827FA238(ctx, base);
  const uint64_t result = ctx.r3.u64;
  const uint32_t capacity = guest::LoadU32(base, poller + kCapacity);
  const uint32_t write = guest::LoadU32(base, poller + kWrite);
  if (result && capacity && write < capacity) {
    const uint32_t samples = guest::LoadU32(base, poller + kSamples);
    const auto sample = [&](uint32_t index) { return guest::HostPtr(base, samples + index * kSampleSize); };
    if (waiting) UseNewest(guest::HostPtr(base, out), sample(NewestIndex(write, capacity)));
  }
  ctx.r3.u64 = section;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = result;
  ctx.lr = lr;
}
