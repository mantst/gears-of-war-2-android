// SPDX-License-Identifier: BSD-3-Clause
package com.santiquiroz.gow2recomp;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Process;
import android.os.SystemClock;
import android.util.Log;
import android.view.Gravity;
import android.widget.FrameLayout;
import android.widget.ProgressBar;

import java.io.File;

/**
 * Restarts the game. Runs in a process of its own: waits until the game's process has ended (and ends
 * it when it does not), then opens the game again.
 */
public final class RestartActivity extends Activity {
    static final String EXTRA_GAME_PID = "game_pid";
    private static final String TAG = "gow2";
    private static final long EXIT_WAIT_MS = 5000;
    private static final long KILL_WAIT_MS = 1500;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        FrameLayout screen = new FrameLayout(this);
        screen.setBackgroundColor(0xFF000000);
        screen.addView(new ProgressBar(this), new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER));
        setContentView(screen);
        int pid = getIntent().getIntExtra(EXTRA_GAME_PID, 0);
        new Thread(() -> restart(pid), "restart").start();
    }

    private void restart(int pid) {
        if (pid > 0 && pid != Process.myPid() && !waitForExit(pid, EXIT_WAIT_MS)) {
            Log.w(TAG, "the game did not end by itself, ending process " + pid);
            Process.killProcess(pid);
            waitForExit(pid, KILL_WAIT_MS);
        }
        runOnUiThread(() -> {
            startActivity(new Intent(this, Gow2Activity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK));
            finish();
        });
    }

    private static boolean waitForExit(int pid, long limitMs) {
        File process = new File("/proc/" + pid);
        long end = SystemClock.elapsedRealtime() + limitMs;
        while (process.exists()) {
            if (SystemClock.elapsedRealtime() >= end) {
                return false;
            }
            SystemClock.sleep(50);
        }
        return true;
    }
}
