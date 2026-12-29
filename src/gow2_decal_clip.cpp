// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Ground decals at less than 100 % render scale. sub_8273D5E0 projects a decal's box to a clipping
// rectangle and limits it to the view, whose position it takes as centred in the back buffer, and the
// decals come out cut along straight lines. The rectangle only saves work, so open it to the buffer.
#include "gow2_guest.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc.h>

REXCVAR_DEFINE_BOOL(gow2_decal_clip_fix, true, "graphics",
                    "Do not cut ground decals along straight lines when the render scale is below 100");

REX_EXTERN(__imp__sub_8273D5E0);

// r3 = view family (first word: array of views), r5 = rectangle out (left, top, right, bottom);
// returns 0 when the decal is off screen.
REX_HOOK_RAW(sub_8273D5E0) {
  const uint32_t family = ctx.r3.u32;
  const uint32_t rect = ctx.r5.u32;
  __imp__sub_8273D5E0(ctx, base);
  if (!ctx.r3.u32 || !REXCVAR_GET(gow2_decal_clip_fix)) return;
  const uint32_t view = rex::glue::guest::LoadU32(base, family);
  if (!view) return;
  const uint32_t x = rex::glue::guest::LoadU32(base, view + 56);
  const uint32_t y = rex::glue::guest::LoadU32(base, view + 60);
  if (!x && !y) return;
  rex::glue::guest::StoreU32(base, rect, 0);
  rex::glue::guest::StoreU32(base, rect + 4, 0);
  rex::glue::guest::StoreU32(base, rect + 8, rex::glue::guest::LoadU32(base, view + 64) + 2 * x);
  rex::glue::guest::StoreU32(base, rect + 12, rex::glue::guest::LoadU32(base, view + 68) + 2 * y);
}
