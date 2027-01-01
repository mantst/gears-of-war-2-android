// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Which input devices are attached to the phone. SDL 3.4.14 keeps no keyboard or mouse list on
// Android, so Android itself is asked through JNI.

#pragma once

#if defined(__ANDROID__)

namespace rex::glue {

bool PhysicalKeyboardConnected();
bool ExternalMouseConnected();
bool TouchscreenPresent();
// The battery's temperature in degrees Celsius, the one apps may read; 0 when unknown.
float BatteryTemperature();
// Opens the app again once this process has ended (RestartActivity). False when Android refuses.
bool RestartApp();
// Opens the app's "Report a problem" dialog. False when the app has none.
bool ShowProblemReport();
// Whether the phone's graphics chip is an Adreno, the one Qualcomm's GSR filter is made for.
bool HasAdrenoGpu();
// For a wanted exit. The process then ends without onPause, where the app removes its marker
// (LaunchMarker.java); left behind, the next start says that the game closed unexpectedly.
void RemoveLaunchMarker();
// Asks for the lowest screen refresh rate that suits a frame limit; 0 = no preference.
void SetPanelRate(int frames_per_second);
// Stick movement at once instead of with the next screen refresh (Android 11+). False when that is not possible.
bool SetQuickPadEvents(bool on);

}  // namespace rex::glue

#endif
