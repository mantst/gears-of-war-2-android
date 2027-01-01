// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
#include "gow2_pause.h"
#include "gow2_options_overlay.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

#include <rex/cvar.h>
#include <rex/kernel/xam/xsession.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/ui/presenter.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

#if defined(__ANDROID__)
#include <jni.h>
#endif

#if defined(__ANDROID__)
REXCVAR_DEFINE_BOOL(gow2_pause_when_idle, true, "UI",
                    "Stop the game while the options menu is open or another app is on screen; never in a network game");
#else
REXCVAR_DEFINE_BOOL(gow2_pause_when_idle, false, "UI",
                    "Stop the game while the options menu is open; never in a network game");
#endif

namespace rex::glue::pause {
namespace {

using Clock = std::chrono::steady_clock;

std::mutex g_mutex;
std::condition_variable g_changed;
bool g_menu_open = false;
bool g_away = false;
bool g_left = false;  // the app left the screen and the engine has not seen it yet
Clock::time_point g_run_until{};

template <typename Edit>
void Change(Edit edit) {
  {
    std::lock_guard lock(g_mutex);
    edit();
  }
  g_changed.notify_all();
}

// g_mutex is held.
bool Wanted() {
  if (!g_menu_open && !g_away) return false;
  return REXCVAR_GET(gow2_pause_when_idle) && Clock::now() >= g_run_until;
}

// The menu leaves its redraws to the game's frames as long as those arrive, so the last frame before a
// pause leaves it waiting for one that never comes. Asking again gets it to redraw on its own.
void RedrawMenu() {
  auto* runtime = rex::Runtime::instance();
  if (!runtime || !runtime->app_context()) return;
  runtime->app_context()->CallInUIThreadDeferred([] {
    auto* current = rex::Runtime::instance();
    if (current && current->display_window()) current->display_window()->RequestPresenterUIPaintFromUIThread();
  });
}

}  // namespace

// Other players' games go on, and they would drop a player who stops answering.
bool InNetworkSession() { return rex::kernel::xam::SessionRegistry().AnyActive(); }

void SetMenuOpen(bool open) {
  Change([open] { g_menu_open = open; });
}

void SetAway(bool away) {
  Change([away] {
    g_away = away;
    if (away) g_left = true;
  });
}

bool TakeLeft() {
  std::lock_guard lock(g_mutex);
  const bool left = g_left;
  g_left = false;
  return left && REXCVAR_GET(gow2_pause_when_idle) && !InNetworkSession();
}

void RunBriefly() {
  Change([] { g_run_until = Clock::now() + std::chrono::seconds(5); });
}

bool WaitsForPicture() { return rex::ui::LoadingHeld() && !InNetworkSession(); }

bool WaitWhilePaused() {
  std::unique_lock lock(g_mutex);
  if (!Wanted()) return false;
  if (InNetworkSession()) {
    static bool logged = false;
    if (!logged) REXLOG_INFO("PAUSE not in a network session");
    logged = true;
    return false;
  }
  const auto start = Clock::now();
  REXLOG_INFO("PAUSE on ({})", g_away ? "away" : "menu");
  // With no sound taken from its queue the game's mixer waits as well.
  rex::cvar::SetFlagByName("audio_hold", "true");
  // The timeout covers a setting changed elsewhere and the end of RunBriefly.
  while (Wanted()) {
    // Longer than the time a game frame counts as recent (kGuestOutputLiveWindowMs).
    g_changed.wait_for(lock, std::chrono::milliseconds(120));
    if (!Wanted() || g_away) continue;
    lock.unlock();
    RedrawMenu();
    lock.lock();
  }
  rex::cvar::SetFlagByName("audio_hold", "false");
  REXLOG_INFO("PAUSE off after {:.1f} s", std::chrono::duration<double>(Clock::now() - start).count());
  return true;
}

}  // namespace rex::glue::pause

#if defined(__ANDROID__)
extern "C" JNIEXPORT void JNICALL
Java_com_santiquiroz_gow2recomp_Gow2Activity_nativeSetAway(JNIEnv*, jclass, jboolean away) {
  if (away == JNI_TRUE) rex::glue::options::SaveOpenMenuForAway();
  rex::glue::pause::SetAway(away == JNI_TRUE);
}
#endif
