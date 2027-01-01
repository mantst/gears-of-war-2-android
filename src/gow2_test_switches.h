// SPDX-License-Identifier: BSD-3-Clause
//
// Whether the switches of the port's own tests (command file, scripted pads, cheats, turning by itself) do anything.
// The phone app leaves them out, so a settings file from a test cannot turn them on; build with
// -DGOW2_ANDROID_TEST_SWITCHES=ON to have them.
#pragma once

namespace rex::glue {

#if defined(__ANDROID__) && !defined(GOW2_ANDROID_TEST_SWITCHES)
inline constexpr bool kTestSwitches = false;
#else
inline constexpr bool kTestSwitches = true;
#endif

}  // namespace rex::glue
